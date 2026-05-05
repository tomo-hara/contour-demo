#ifndef PIPELINE_H
#define PIPELINE_H

// 파이프라인 인터페이스.
//
// 이 헤더는 C++17 단위(MainWindow.cpp 등)에서 include 되지만, 구현 파일
// Pipeline.cpp 는 strict C++98 + POSIX pthread 만 사용한다 (CMakeLists.txt 에서
// set_source_files_properties 로 강제). 따라서 헤더는 표준 라이브러리 외의
// 다른 의존성을 가지지 않도록 의도적으로 단순하게 유지한다.
//
// (a) 처리 단계
//     LoadThread(I/O) -> ProcessThread(CPU) -> SaveThread(I/O)
// (b) 버퍼링
//     Version A — 3개의 사전 할당 슬롯을 (i+1)%3 으로 순환.
// (c) 동기화
//     각 슬롯의 loadDone/procDone/saveDone 플래그 + mutex + condvar.
//
// POSIX pthread 외 대안:
//   - C++11 std::thread / std::mutex / std::condition_variable
//       이식성이 가장 좋고 표준이지만 C++98 빌드에서 사용 불가.
//   - Qt 의 QThread / QMutex / QWaitCondition
//       Qt 가 이미 링크되어 있어 도입 비용은 적지만, 이번 모듈의 목적
//       (외부 의존을 최소화한 클래식 C++ 학습) 과 어긋난다.
//   - macOS Grand Central Dispatch (libdispatch)
//       성능은 우수하나 Apple 한정 API 라 이식성 떨어짐.
//   - Windows API (CreateThread, CRITICAL_SECTION) — 비-POSIX.
//   - OpenMP — 데이터 병렬용. 파이프라인과 같은 작업 병렬에는 부적합.

#include <string>

namespace pipeline {

// 메인 UI 가 파이프라인에 enqueue 하는 단일 작업 단위.
//   inputPath  : 원본 이미지 파일 경로
//   outputPath : 저장 경로 (확장자 포함). 비어 있으면 저장 단계는 skip.
//   opIndex    : ImageProcessor 의 Operation 인덱스 (콤보박스와 동일)
//                  0=Grayscale 1=Binary 2=Convolve 3=Edge
//                  4=Contour OpenCV 5=Contour Pure C++98
//   threshold  : 슬라이더 값 (0..255)
//   jobId      : 메인 UI 가 식별용으로 부여하는 일련번호
struct Job {
    std::string inputPath;
    std::string outputPath;
    int         opIndex;
    int         threshold;
    long        jobId;

    Job() : opIndex(0), threshold(128), jobId(0) {}
};

// 외부에서 관찰 가능한 파이프라인 통계 (스냅샷).
// MainWindow 는 QTimer 로 주기적으로 snapshot() 을 폴링하여 상태바를 갱신한다.
struct Stats {
    long enqueued;       // enqueue 된 작업 수
    long loaded;         // Load 단계 완료 수
    long processed;      // Process 단계 완료 수
    long saved;          // Save 단계 완료 수
    long failed;         // 어느 단계에서든 실패한 작업 수
    long lastDoneJobId;  // 가장 최근에 모든 단계가 끝난 jobId (없으면 -1)
    std::string lastOutputPath;  // 같은 jobId 의 결과 파일 경로 (UI 미리보기용)

    Stats() : enqueued(0), loaded(0), processed(0), saved(0),
              failed(0), lastDoneJobId(-1) {}
};

// 파이프라인 본체.
// - 생성 시점에는 스레드를 만들지 않는다.
// - start() 가 호출되어야 3개 워커 스레드가 기동된다.
// - submit() 으로 작업을 enqueue 하며, 호출 측은 즉시 반환된다.
// - stop() 은 graceful shutdown: 큐에 남은 작업도 drain 후 종료.
//   abort() 는 즉시 종료(미처리 작업은 취소).
//
// Pimpl 로 pthread/내부 자료구조를 헤더에서 격리한다.
class Pipeline {
public:
    // 구현 단위에서 정의되는 내부 상태. pthread thunk 가 cast 가능하도록
    // public forward 선언만 둔다 (정의는 Pipeline.cpp 안에서만 보임).
    struct Impl;

    Pipeline();
    ~Pipeline();

    void start();
    void stop();    // drain
    void abort();   // immediate

    // 작업을 큐에 추가한다. start() 이전에 호출해도 무방하다 (start 후 처리됨).
    void submit(const Job& job);

    // 비차단 통계 스냅샷.
    Stats snapshot() const;

    // 모든 enqueue 된 작업이 완료될 때까지 대기 (테스트/배치 종료용).
    void waitIdle() const;

private:
    // 복사 금지 (C++98 스타일).
    Pipeline(const Pipeline&);
    Pipeline& operator=(const Pipeline&);

    Impl* d_;
};

} // namespace pipeline

#endif
