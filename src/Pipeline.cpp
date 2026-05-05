// 파이프라인 구현 — strict C++98 + POSIX pthread.
//
// 이 파일은 CMakeLists.txt 에서 -std=c++98 로 컴파일되며, 다음 C++11 이후
// 기능은 사용하지 않는다: auto, range-based for, lambda, nullptr, override,
// constexpr, std::thread, std::mutex, std::atomic, std::chrono, ...
//
// 디스크 I/O 와 처리 함수는 main 단위(C++17)에서 구현된 두 개의 정적 진입점
// 을 통해 호출한다. 이 컴파일 단위는 OpenCV/Qt 헤더를 직접 포함하지 않는다.

#include "Pipeline.h"

#include <pthread.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <queue>
#include <vector>

// ─── 외부에서 제공되는 처리 진입점 ─────────────────────────────────────────
// Pipeline 은 파일 경로만 다루며, 실제 OpenCV/Qt 작업은 main 단위에 정의된
// 아래 두 함수에 위임한다.
//   processFile : inputPath -> tempPath 에 결과 이미지를 기록.
//   moveFile    : tempPath -> outputPath 로 파일 이동/복사.
extern "C" int pipeline_processFile(const char* inputPath,
                                    const char* tempPath,
                                    int opIndex,
                                    int threshold);
extern "C" int pipeline_moveFile(const char* tempPath,
                                 const char* outputPath);

namespace pipeline {

namespace {

// ─── 유틸: 임시 파일 경로 생성 ────────────────────────────────────────────
// /tmp/imgproc_<jobId>_<slot>.png 형식. 파이프라인 종료 시 unlink 한다.
std::string makeTempPath(long jobId, int slot) {
    char buf[64];
    std::snprintf(buf, sizeof(buf),
                  "/tmp/imgproc_%ld_%d.png", jobId, slot);
    return std::string(buf);
}

// pthread_mutex 의 RAII lock guard. C++11 의 std::lock_guard 대용.
class MutexLock {
public:
    explicit MutexLock(pthread_mutex_t* m) : m_(m) {
        pthread_mutex_lock(m_);
    }
    ~MutexLock() { pthread_mutex_unlock(m_); }
private:
    MutexLock(const MutexLock&);
    MutexLock& operator=(const MutexLock&);
    pthread_mutex_t* m_;
};

// 슬롯별 진행 상태. Version A 의 grabDone/procDone/saveDone 과 동일 의미.
struct Slot {
    Job  job;             // 현재 슬롯에 적재된 작업
    bool loadDone;        // Load 완료, Process 가능
    bool procDone;        // Process 완료, Save 가능
    bool saveDone;        // Save 완료(또는 비어 있음), Load 가능
    bool failed;          // 어느 단계에서든 실패하면 true
    std::string tmpPath;  // 임시 결과 파일 경로

    Slot() : loadDone(false), procDone(false),
             saveDone(true), failed(false) {}
};

} // anonymous namespace

// ─── Pipeline::Impl ─────────────────────────────────────────────────────────
// 헤더에서 Pipeline::Impl 을 forward 선언했으므로, 정의는 반드시
// pipeline::Pipeline 의 nested type 으로 풀어 써야 한다.

struct Pipeline::Impl {
    pthread_mutex_t mtx;
    pthread_cond_t  cvLoad;   // Save -> Load 알림 (빈 슬롯 발생)
    pthread_cond_t  cvProc;   // Load -> Process 알림 (Load 완료)
    pthread_cond_t  cvSave;   // Process -> Save 알림 (Process 완료)
    pthread_cond_t  cvIdle;   // 모든 단계가 비었음 (waitIdle 용)

    // Version A 의 3-슬롯 순환 버퍼.
    static const int N = 3;
    std::vector<Slot> slots;

    // Load 스레드는 작업을 외부 큐(jobs)에서 꺼내 빈 슬롯에 넣는다.
    std::queue<Job> jobs;

    bool stopRequested;
    bool abortRequested;

    pthread_t thLoad;
    pthread_t thProc;
    pthread_t thSave;
    bool      threadsStarted;

    Stats stats;

    Impl()
        : slots(N),
          stopRequested(false),
          abortRequested(false),
          threadsStarted(false)
    {
        pthread_mutex_init(&mtx, 0);
        pthread_cond_init(&cvLoad, 0);
        pthread_cond_init(&cvProc, 0);
        pthread_cond_init(&cvSave, 0);
        pthread_cond_init(&cvIdle, 0);
    }

    ~Impl() {
        pthread_cond_destroy(&cvIdle);
        pthread_cond_destroy(&cvSave);
        pthread_cond_destroy(&cvProc);
        pthread_cond_destroy(&cvLoad);
        pthread_mutex_destroy(&mtx);
    }

    // 모든 슬롯이 비어있고 큐도 비었는지.
    bool isFullyIdleLocked() const {
        if (!jobs.empty()) return false;
        for (int i = 0; i < N; ++i) {
            if (!slots[i].saveDone) return false;
            if (slots[i].loadDone || slots[i].procDone) return false;
        }
        return true;
    }

    // ── Load 루프 ────────────────────────────────────────────────────────
    void loadLoop() {
        int idx = 0;
        for (;;) {
            Job job;
            // (1) 빈 슬롯 + 작업이 모두 준비될 때까지 대기.
            {
                MutexLock lk(&mtx);
                for (;;) {
                    if (abortRequested) return;
                    if (stopRequested && jobs.empty() &&
                        isFullyIdleLocked()) {
                        return;
                    }
                    if (slots[idx].saveDone && !jobs.empty()) {
                        job = jobs.front();
                        jobs.pop();
                        slots[idx].saveDone = false;
                        slots[idx].loadDone = false;
                        slots[idx].procDone = false;
                        slots[idx].failed   = false;
                        slots[idx].job      = job;
                        slots[idx].tmpPath  = makeTempPath(job.jobId, idx);
                        break;
                    }
                    pthread_cond_wait(&cvLoad, &mtx);
                }
            }

            // (2) 실제 Load: 입력 파일 존재/크기 검사 (자료의 Grab 단계).
            //     이미지 디코딩은 Process 단계에서 한다.
            bool ok = true;
            {
                std::FILE* fp = std::fopen(job.inputPath.c_str(), "rb");
                if (!fp) {
                    ok = false;
                } else {
                    std::fseek(fp, 0, SEEK_END);
                    long sz = std::ftell(fp);
                    std::fclose(fp);
                    if (sz <= 0) ok = false;
                }
            }

            // (3) 결과 게시 + Process 깨우기.
            {
                MutexLock lk(&mtx);
                slots[idx].loadDone = true;
                slots[idx].failed   = !ok;
                stats.loaded += 1;
                if (!ok) stats.failed += 1;
                pthread_cond_broadcast(&cvProc);
            }

            idx = (idx + 1) % N;
        }
    }

    // ── Process 루프 ─────────────────────────────────────────────────────
    void procLoop() {
        int idx = 0;
        for (;;) {
            Job job;
            std::string tmpPath;
            bool failedFromLoad = false;
            {
                MutexLock lk(&mtx);
                for (;;) {
                    if (abortRequested) return;
                    if (stopRequested && jobs.empty() &&
                        isFullyIdleLocked()) {
                        return;
                    }
                    if (slots[idx].loadDone) {
                        slots[idx].loadDone = false;
                        job = slots[idx].job;
                        tmpPath = slots[idx].tmpPath;
                        failedFromLoad = slots[idx].failed;
                        break;
                    }
                    pthread_cond_wait(&cvProc, &mtx);
                }
            }

            // 실제 Process: 다른 컴파일 단위에 위임.
            bool ok = !failedFromLoad;
            if (ok) {
                int rc = pipeline_processFile(job.inputPath.c_str(),
                                              tmpPath.c_str(),
                                              job.opIndex,
                                              job.threshold);
                if (rc != 0) ok = false;
            }

            {
                MutexLock lk(&mtx);
                slots[idx].procDone = true;
                if (!ok && !slots[idx].failed) {
                    slots[idx].failed = true;
                    stats.failed += 1;
                }
                stats.processed += 1;
                pthread_cond_broadcast(&cvSave);
            }

            idx = (idx + 1) % N;
        }
    }

    // ── Save 루프 ────────────────────────────────────────────────────────
    void saveLoop() {
        int idx = 0;
        for (;;) {
            Job job;
            std::string tmpPath;
            bool failed = false;
            {
                MutexLock lk(&mtx);
                for (;;) {
                    if (abortRequested) return;
                    if (stopRequested && jobs.empty() &&
                        isFullyIdleLocked()) {
                        return;
                    }
                    if (slots[idx].procDone) {
                        slots[idx].procDone = false;
                        job = slots[idx].job;
                        tmpPath = slots[idx].tmpPath;
                        failed = slots[idx].failed;
                        break;
                    }
                    pthread_cond_wait(&cvSave, &mtx);
                }
            }

            // outputPath 가 비어 있으면 미리보기 전용 (임시 파일을 그대로 노출).
            if (!failed && !job.outputPath.empty()) {
                int rc = pipeline_moveFile(tmpPath.c_str(),
                                           job.outputPath.c_str());
                if (rc != 0) failed = true;
            }

            {
                MutexLock lk(&mtx);
                slots[idx].saveDone = true;
                if (failed && !slots[idx].failed) {
                    slots[idx].failed = true;
                    stats.failed += 1;
                }
                stats.saved += 1;
                stats.lastDoneJobId = job.jobId;
                if (!failed) {
                    stats.lastOutputPath = job.outputPath.empty()
                                               ? tmpPath
                                               : job.outputPath;
                } else {
                    stats.lastOutputPath.clear();
                }
                pthread_cond_broadcast(&cvLoad);
                pthread_cond_broadcast(&cvIdle);
            }

            idx = (idx + 1) % N;
        }
    }
};

// ─── pthread thunks ─────────────────────────────────────────────────────────
// pthread_create 시그니처가 (void*) -> void* 라 멤버 함수를 직접 등록할 수
// 없어 정적 launcher 를 둔다. 본 namespace 안에 두면 Impl 은 같은 클래스의
// 친구 범위에 자연스레 포함된다.
extern "C" {
    static void* pipeline_loadThunk(void* arg) {
        static_cast<Pipeline::Impl*>(arg)->loadLoop();
        return 0;
    }
    static void* pipeline_procThunk(void* arg) {
        static_cast<Pipeline::Impl*>(arg)->procLoop();
        return 0;
    }
    static void* pipeline_saveThunk(void* arg) {
        static_cast<Pipeline::Impl*>(arg)->saveLoop();
        return 0;
    }
}

// ─── Pipeline 본체 ──────────────────────────────────────────────────────────

Pipeline::Pipeline() : d_(new Impl()) {}

Pipeline::~Pipeline() {
    abort();
    delete d_;
}

void Pipeline::start() {
    if (d_->threadsStarted) return;
    d_->threadsStarted = true;
    pthread_create(&d_->thLoad, 0, &pipeline_loadThunk, d_);
    pthread_create(&d_->thProc, 0, &pipeline_procThunk, d_);
    pthread_create(&d_->thSave, 0, &pipeline_saveThunk, d_);
}

void Pipeline::stop() {
    if (!d_->threadsStarted) return;
    {
        MutexLock lk(&d_->mtx);
        d_->stopRequested = true;
        pthread_cond_broadcast(&d_->cvLoad);
        pthread_cond_broadcast(&d_->cvProc);
        pthread_cond_broadcast(&d_->cvSave);
        pthread_cond_broadcast(&d_->cvIdle);
    }
    pthread_join(d_->thLoad, 0);
    pthread_join(d_->thProc, 0);
    pthread_join(d_->thSave, 0);
    d_->threadsStarted = false;
}

void Pipeline::abort() {
    if (!d_->threadsStarted) return;
    {
        MutexLock lk(&d_->mtx);
        d_->abortRequested = true;
        d_->stopRequested  = true;
        pthread_cond_broadcast(&d_->cvLoad);
        pthread_cond_broadcast(&d_->cvProc);
        pthread_cond_broadcast(&d_->cvSave);
        pthread_cond_broadcast(&d_->cvIdle);
    }
    pthread_join(d_->thLoad, 0);
    pthread_join(d_->thProc, 0);
    pthread_join(d_->thSave, 0);
    d_->threadsStarted = false;
}

void Pipeline::submit(const Job& job) {
    MutexLock lk(&d_->mtx);
    d_->jobs.push(job);
    d_->stats.enqueued += 1;
    pthread_cond_broadcast(&d_->cvLoad);
}

Stats Pipeline::snapshot() const {
    MutexLock lk(&d_->mtx);
    return d_->stats;
}

void Pipeline::waitIdle() const {
    MutexLock lk(&d_->mtx);
    while (!d_->abortRequested && !d_->isFullyIdleLocked()) {
        pthread_cond_wait(&d_->cvIdle, &d_->mtx);
    }
}

} // namespace pipeline
