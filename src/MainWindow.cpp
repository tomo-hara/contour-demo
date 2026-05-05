#include "MainWindow.h"
#include <QFileDialog>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QGroupBox>
#include <QMessageBox>

MainWindow::MainWindow(QWidget* parent) : QMainWindow(parent) {
    setupUI();
    setWindowTitle("Image Processor");
    resize(1100, 600);
}

void MainWindow::setupUI() {
    // ── 버튼 ──────────────────────────────────
    m_loadBtn  = new QPushButton("Load Image");
    m_saveBtn  = new QPushButton("Save Result");
    m_applyBtn = new QPushButton("Apply");

    // ── 처리 선택 ─────────────────────────────
    m_processSelector = new QComboBox();
    m_processSelector->addItems({"Grayscale", "Binary", "Blur (3x3)", "Edge Detect"});

    // ── 슬라이더 (이진화 임계값) ──────────────
    m_thresholdSlider = new QSlider(Qt::Horizontal);
    m_thresholdSlider->setRange(0, 255);
    m_thresholdSlider->setValue(128);

    // ── 이미지 뷰 ─────────────────────────────
    m_originalView = new QLabel("Original");
    m_resultView   = new QLabel("Result");
    m_originalView->setAlignment(Qt::AlignCenter);
    m_resultView->setAlignment(Qt::AlignCenter);
    m_originalView->setMinimumSize(480, 480);
    m_resultView->setMinimumSize(480, 480);
    m_originalView->setStyleSheet("border: 1px solid gray;");
    m_resultView->setStyleSheet("border: 1px solid gray;");

    // ── 레이아웃 조립 ─────────────────────────
    auto* imageLayout = new QHBoxLayout();
    imageLayout->addWidget(m_originalView);
    imageLayout->addWidget(m_resultView);

    auto* controlLayout = new QHBoxLayout();
    controlLayout->addWidget(m_loadBtn);
    controlLayout->addWidget(m_processSelector);
    controlLayout->addWidget(m_thresholdSlider);
    controlLayout->addWidget(m_applyBtn);
    controlLayout->addWidget(m_saveBtn);

    auto* mainLayout = new QVBoxLayout();
    mainLayout->addLayout(imageLayout);
    mainLayout->addLayout(controlLayout);

    auto* central = new QWidget();
    central->setLayout(mainLayout);
    setCentralWidget(central);

    // ── 시그널 연결 ───────────────────────────
    connect(m_loadBtn,  &QPushButton::clicked, this, &MainWindow::onLoadImage);
    connect(m_saveBtn,  &QPushButton::clicked, this, &MainWindow::onSaveImage);
    connect(m_applyBtn, &QPushButton::clicked, this, &MainWindow::onApplyProcess);
}

// cv::Mat → QPixmap → QLabel
void MainWindow::displayMat(const cv::Mat& mat, QLabel* target) {
    cv::Mat rgb;
    if (mat.channels() == 1)
        cv::cvtColor(mat, rgb, cv::COLOR_GRAY2RGB);
    else
        cv::cvtColor(mat, rgb, cv::COLOR_BGR2RGB);

    QImage img(rgb.data, rgb.cols, rgb.rows,
               static_cast<int>(rgb.step), QImage::Format_RGB888);
    target->setPixmap(
        QPixmap::fromImage(img).scaled(target->size(),
            Qt::KeepAspectRatio, Qt::SmoothTransformation));
}

void MainWindow::onLoadImage() {
    QString path = QFileDialog::getOpenFileName(
        this, "Open Image", "",
        "Images (*.png *.jpg *.jpeg *.bmp *.tif)");
    if (path.isEmpty()) return;

    if (!m_processor.load(path.toStdString())) {
        QMessageBox::warning(this, "Error", "Failed to load image.");
        return;
    }
    displayMat(m_processor.getOriginal(), m_originalView);
    m_resultView->setText("Result");
}

void MainWindow::onApplyProcess() {
    if (!m_processor.isLoaded()) {
        QMessageBox::information(this, "Info", "Load an image first.");
        return;
    }

    cv::Mat result;
    const int idx = m_processSelector->currentIndex();

    if (idx == 0) {                                   // Grayscale
        result = m_processor.toGrayscale();
    } else if (idx == 1) {                            // Binary
        result = m_processor.toBinary(m_thresholdSlider->value());
    } else if (idx == 2) {                            // Blur
        cv::Mat kernel = cv::Mat::ones(3, 3, CV_32F) / 9.0f;
        result = m_processor.convolve(kernel);
    } else {                                          // Edge Detect
        result = m_processor.edgeDetect();
    }

    displayMat(result, m_resultView);
}

void MainWindow::onSaveImage() {
    if (!m_processor.isLoaded()) return;
    QString path = QFileDialog::getSaveFileName(
        this, "Save Image", "", "Images (*.png *.jpg)");
    if (path.isEmpty()) return;

    m_processor.save(path.toStdString())
        ? QMessageBox::information(this, "Saved", "Image saved successfully.")
        : QMessageBox::warning(this, "Error", "Failed to save image.");
}