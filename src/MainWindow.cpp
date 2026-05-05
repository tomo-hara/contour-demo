#include "MainWindow.h"

#include "ImageProcessor.h"

#include <QComboBox>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QImage>
#include <QLabel>
#include <QMessageBox>
#include <QPixmap>
#include <QPushButton>
#include <QSlider>
#include <QStatusBar>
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

    auto* mainLayout = new QVBoxLayout(central);
    mainLayout->addLayout(topBar);
    mainLayout->addLayout(imageRow, 1);

    statusBar()->showMessage("Ready");

    connect(loadButton_, &QPushButton::clicked, this, &MainWindow::onLoad);
    connect(applyButton_, &QPushButton::clicked, this, &MainWindow::onApply);
    connect(saveButton_, &QPushButton::clicked, this, &MainWindow::onSave);
    connect(thresholdSlider_, &QSlider::valueChanged, this, &MainWindow::onThresholdChanged);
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
    if (originalImage_.empty()) {
        return;
    }

    const int op = opCombo_->currentIndex();
    const int threshold = thresholdSlider_->value();

    switch (op) {
    case 0:
        resultImage_ = ImageProcessor::toGrayscale(originalImage_);
        break;
    case 1:
        resultImage_ = ImageProcessor::toBinary(originalImage_, threshold);
        break;
    case 2: {
        cv::Mat kernel = (cv::Mat_<float>(3, 3) <<
                          0, -1, 0,
                         -1, 5, -1,
                          0, -1, 0);
        resultImage_ = ImageProcessor::convolve(originalImage_, kernel);
        break;
    }
    case 3:
        resultImage_ = ImageProcessor::edgeDetect(originalImage_, threshold);
        break;
    case 4:
        resultImage_ = ImageProcessor::contourFindHullOpenCV(originalImage_, threshold);
        break;
    case 5:
        resultImage_ = ImageProcessor::contourBoundingRectPureCpp(originalImage_, threshold);
        break;
    default:
        return;
    }

    if (resultImage_.empty()) {
        QMessageBox::warning(this, "Apply failed", "Processing returned empty image.");
        saveButton_->setEnabled(false);
        return;
    }

    displayResult();
    saveButton_->setEnabled(true);
    statusBar()->showMessage(QString("Applied: %1 (threshold=%2)")
                                 .arg(opCombo_->currentText())
                                 .arg(threshold));
}

void MainWindow::onSave() {
    if (resultImage_.empty()) {
        return;
    }

    const QString path = QFileDialog::getSaveFileName(
        this, "Save Image", "result.png",
        "PNG (*.png);;JPEG (*.jpg *.jpeg);;BMP (*.bmp)");
    if (path.isEmpty()) {
        return;
    }

    if (!ImageProcessor::save(path.toStdString(), resultImage_)) {
        QMessageBox::warning(this, "Save failed", "Could not write image: " + path);
        return;
    }
    statusBar()->showMessage("Saved: " + path);
}

void MainWindow::onThresholdChanged(int value) {
    thresholdValueLabel_->setText(QString::number(value));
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
