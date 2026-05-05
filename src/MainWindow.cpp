#include "MainWindow.h"

#include "ImageProcessor.h"

#include <QComboBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QImage>
#include <QLabel>
#include <QMessageBox>
#include <QPixmap>
#include <QPushButton>
#include <QSlider>
#include <QStatusBar>
#include <QStringList>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>

#include <opencv2/imgproc.hpp>

namespace {

QImage matToQImage(const cv::Mat& mat) {
    if (mat.empty()) {
        return QImage();
    }

    if (mat.type() == CV_8UC1) {
        QImage img(mat.data, mat.cols, mat.rows,
                   static_cast<int>(mat.step), QImage::Format_Grayscale8);
        return img.copy();
    }

    if (mat.type() == CV_8UC3) {
        cv::Mat rgb;
        cv::cvtColor(mat, rgb, cv::COLOR_BGR2RGB);
        QImage img(rgb.data, rgb.cols, rgb.rows,
                   static_cast<int>(rgb.step), QImage::Format_RGB888);
        return img.copy();
    }

    if (mat.type() == CV_8UC4) {
        cv::Mat rgba;
        cv::cvtColor(mat, rgba, cv::COLOR_BGRA2RGBA);
        QImage img(rgba.data, rgba.cols, rgba.rows,
                   static_cast<int>(rgba.step), QImage::Format_RGBA8888);
        return img.copy();
    }

    cv::Mat converted;
    mat.convertTo(converted, CV_8U);
    if (converted.channels() == 1) {
        QImage img(converted.data, converted.cols, converted.rows,
                   static_cast<int>(converted.step), QImage::Format_Grayscale8);
        return img.copy();
    }
    cv::Mat rgb;
    cv::cvtColor(converted, rgb, cv::COLOR_BGR2RGB);
    QImage img(rgb.data, rgb.cols, rgb.rows,
               static_cast<int>(rgb.step), QImage::Format_RGB888);
    return img.copy();
}

} // namespace

MainWindow::MainWindow(QWidget* parent) : QMainWindow(parent) {
    setWindowTitle("ImageProcessor");

    auto* central = new QWidget(this);
    setCentralWidget(central);

    loadButton_ = new QPushButton("Load", this);
    applyButton_ = new QPushButton("Apply", this);
    saveButton_ = new QPushButton("Save", this);
    batchButton_ = new QPushButton("Batch Folder", this);
    applyButton_->setEnabled(false);
    saveButton_->setEnabled(false);

    opCombo_ = new QComboBox(this);
    opCombo_->addItem("Grayscale");
    opCombo_->addItem("Binary");
    opCombo_->addItem("Convolve (Sharpen)");
    opCombo_->addItem("Edge Detect");
    opCombo_->addItem("Contour (OpenCV: FindContours + ConvexHull)");
    opCombo_->addItem("Contour (Pure C++98: BoundingRect + Bilinear + LSM)");

    thresholdSlider_ = new QSlider(Qt::Horizontal, this);
    thresholdSlider_->setRange(0, 255);
    thresholdSlider_->setValue(128);
    thresholdValueLabel_ = new QLabel("128", this);
    thresholdValueLabel_->setMinimumWidth(40);

    auto* topBar = new QHBoxLayout();
    topBar->addWidget(loadButton_);
    topBar->addWidget(new QLabel("Operation:", this));
    topBar->addWidget(opCombo_);
    topBar->addWidget(new QLabel("Threshold:", this));
    topBar->addWidget(thresholdSlider_, 1);
    topBar->addWidget(thresholdValueLabel_);
    topBar->addWidget(applyButton_);
    topBar->addWidget(saveButton_);
    topBar->addWidget(batchButton_);

    originalLabel_ = new QLabel("Original", this);
    resultLabel_ = new QLabel("Result", this);
    for (QLabel* label : {originalLabel_, resultLabel_}) {
        label->setAlignment(Qt::AlignCenter);
        label->setMinimumSize(400, 400);
        label->setStyleSheet("background-color: #202020; color: #cccccc; border: 1px solid #444;");
    }

    auto* imageRow = new QHBoxLayout();
    imageRow->addWidget(originalLabel_, 1);
    imageRow->addWidget(resultLabel_, 1);

    statsLabel_ = new QLabel("Pipeline: idle", this);
    statsLabel_->setStyleSheet(
        "font-family: monospace; color: #88ccff; padding: 2px 6px;");

    auto* mainLayout = new QVBoxLayout(central);
    mainLayout->addLayout(topBar);
    mainLayout->addLayout(imageRow, 1);
    mainLayout->addWidget(statsLabel_);

    statusBar()->showMessage("Ready");

    connect(loadButton_, &QPushButton::clicked, this, &MainWindow::onLoad);
    connect(applyButton_, &QPushButton::clicked, this, &MainWindow::onApply);
    connect(saveButton_, &QPushButton::clicked, this, &MainWindow::onSave);
    connect(batchButton_, &QPushButton::clicked, this, &MainWindow::onBatch);
    connect(thresholdSlider_, &QSlider::valueChanged, this,
            &MainWindow::onThresholdChanged);

    // 파이프라인 기동. 워커 스레드 3개(Load/Process/Save)가 즉시 시작된다.
    pipeline_.start();

    // 워커 스레드는 Qt 시그널을 직접 발행하지 않는다(스레드 안전성 이슈).
    // 메인 스레드 QTimer로 통계를 폴링하여 UI를 갱신한다.
    pollTimer_ = new QTimer(this);
    pollTimer_->setInterval(100);
    connect(pollTimer_, &QTimer::timeout, this, &MainWindow::pollPipeline);
    pollTimer_->start();
}

MainWindow::~MainWindow() {
    // 안전한 종료: 큐가 빌 때까지 기다린 뒤 join.
    pipeline_.stop();
}

void MainWindow::onLoad() {
    const QString path = QFileDialog::getOpenFileName(
        this, "Load Image", QString(),
        "Images (*.png *.jpg *.jpeg *.bmp *.tif *.tiff)");
    if (path.isEmpty()) {
        return;
    }

    cv::Mat image = ImageProcessor::load(path.toStdString());
    if (image.empty()) {
        QMessageBox::warning(this, "Load failed", "Could not read image: " + path);
        return;
    }

    originalImage_ = image;
    resultImage_ = cv::Mat();
    lastInputPath_ = path;
    displayOriginal();
    resultLabel_->setText("Result");
    resultLabel_->setPixmap(QPixmap());
    applyButton_->setEnabled(true);
    saveButton_->setEnabled(false);
    statusBar()->showMessage(QString("Loaded: %1 (%2x%3)")
                                 .arg(path)
                                 .arg(image.cols)
                                 .arg(image.rows));
}

void MainWindow::onApply() {
    if (lastInputPath_.isEmpty()) {
        return;
    }
    // Apply 는 outputPath 를 비워둔 채 enqueue. 파이프라인은 임시 파일에
    // 결과를 쓰고 stats.lastOutputPath 로 노출하므로, polling 시점에 그 파일을
    // 로드해 미리보기로 표시한다.
    pipeline::Job job;
    job.inputPath  = lastInputPath_.toStdString();
    job.outputPath = "";
    job.opIndex    = opCombo_->currentIndex();
    job.threshold  = thresholdSlider_->value();
    job.jobId      = nextJobId_++;
    pendingApplyJobId_ = job.jobId;
    pipeline_.submit(job);

    statusBar()->showMessage(
        QString("Enqueued Apply (job=%1, op=%2, thr=%3)")
            .arg(job.jobId)
            .arg(opCombo_->currentText())
            .arg(job.threshold));
}

void MainWindow::onSave() {
    if (resultImage_.empty() && lastInputPath_.isEmpty()) {
        return;
    }
    const QString path = QFileDialog::getSaveFileName(
        this, "Save Image", "result.png",
        "PNG (*.png);;JPEG (*.jpg *.jpeg);;BMP (*.bmp)");
    if (path.isEmpty()) {
        return;
    }
    // Save 는 항상 풀 파이프라인(Load → Process → Save)을 거치게 한다.
    // 단일 작업이라도 처리 단계가 백그라운드 스레드에서 돌아가 UI 가 안 멈춘다.
    pipeline::Job job;
    job.inputPath  = lastInputPath_.toStdString();
    job.outputPath = path.toStdString();
    job.opIndex    = opCombo_->currentIndex();
    job.threshold  = thresholdSlider_->value();
    job.jobId      = nextJobId_++;
    pipeline_.submit(job);

    statusBar()->showMessage(
        QString("Enqueued Save (job=%1) -> %2").arg(job.jobId).arg(path));
}

void MainWindow::onBatch() {
    const QString folder = QFileDialog::getExistingDirectory(
        this, "Choose input folder");
    if (folder.isEmpty()) return;

    const QString outFolder = QFileDialog::getExistingDirectory(
        this, "Choose output folder");
    if (outFolder.isEmpty()) return;

    QDir d(folder);
    QStringList filters;
    filters << "*.png" << "*.jpg" << "*.jpeg" << "*.bmp" << "*.tif" << "*.tiff";
    QFileInfoList files = d.entryInfoList(filters, QDir::Files | QDir::NoSymLinks);

    if (files.isEmpty()) {
        QMessageBox::information(this, "Batch", "No images found in folder.");
        return;
    }

    const int op = opCombo_->currentIndex();
    const int thr = thresholdSlider_->value();
    int submitted = 0;
    for (const QFileInfo& fi : files) {
        const QString outPath = QDir(outFolder).filePath(
            fi.completeBaseName() + "_out." + fi.suffix());
        pipeline::Job job;
        job.inputPath  = fi.absoluteFilePath().toStdString();
        job.outputPath = outPath.toStdString();
        job.opIndex    = op;
        job.threshold  = thr;
        job.jobId      = nextJobId_++;
        pipeline_.submit(job);
        ++submitted;
    }
    statusBar()->showMessage(
        QString("Batch: enqueued %1 jobs (op=%2, thr=%3)")
            .arg(submitted)
            .arg(opCombo_->currentText())
            .arg(thr));
}

void MainWindow::onThresholdChanged(int value) {
    thresholdValueLabel_->setText(QString::number(value));
}

void MainWindow::pollPipeline() {
    pipeline::Stats st = pipeline_.snapshot();

    statsLabel_->setText(
        QString("Pipeline: enq=%1  load=%2  proc=%3  save=%4  fail=%5  "
                "lastJob=%6")
            .arg(st.enqueued)
            .arg(st.loaded)
            .arg(st.processed)
            .arg(st.saved)
            .arg(st.failed)
            .arg(st.lastDoneJobId));

    // Apply 결과 미리보기 — pendingApplyJobId 가 막 완료되면 결과 파일을 로드.
    if (pendingApplyJobId_ >= 0 &&
        st.lastDoneJobId >= pendingApplyJobId_ &&
        !st.lastOutputPath.empty() &&
        st.lastDoneJobId != lastSeenJobId_)
    {
        cv::Mat r = ImageProcessor::load(st.lastOutputPath);
        if (!r.empty()) {
            resultImage_ = r;
            displayResult();
            saveButton_->setEnabled(true);
        }
        lastSeenJobId_ = st.lastDoneJobId;
        pendingApplyJobId_ = -1;
    }
}

void MainWindow::displayOriginal() {
    setLabelImage(originalLabel_, originalImage_);
}

void MainWindow::displayResult() {
    setLabelImage(resultLabel_, resultImage_);
}

void MainWindow::setLabelImage(QLabel* label, const cv::Mat& mat) {
    if (!label) {
        return;
    }
    QImage image = matToQImage(mat);
    if (image.isNull()) {
        label->setPixmap(QPixmap());
        return;
    }
    QPixmap pixmap = QPixmap::fromImage(image)
                         .scaled(label->size(), Qt::KeepAspectRatio, Qt::SmoothTransformation);
    label->setPixmap(pixmap);
}
