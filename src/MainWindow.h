#ifndef MAIN_WINDOW_H
#define MAIN_WINDOW_H

#include <QMainWindow>
#include <opencv2/core.hpp>

#include "Pipeline.h"

class QLabel;
class QPushButton;
class QComboBox;
class QSlider;
class QTimer;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget* parent = nullptr);
    ~MainWindow();

private:
    void onLoad();
    void onApply();
    void onSave();
    void onBatch();
    void onThresholdChanged(int value);
    void pollPipeline();

    void displayOriginal();
    void displayResult();
    void setLabelImage(QLabel* label, const cv::Mat& mat);

    QLabel* originalLabel_ = nullptr;
    QLabel* resultLabel_ = nullptr;
    QLabel* thresholdValueLabel_ = nullptr;
    QLabel* statsLabel_ = nullptr;
    QPushButton* loadButton_ = nullptr;
    QPushButton* applyButton_ = nullptr;
    QPushButton* saveButton_ = nullptr;
    QPushButton* batchButton_ = nullptr;
    QComboBox* opCombo_ = nullptr;
    QSlider* thresholdSlider_ = nullptr;
    QTimer* pollTimer_ = nullptr;

    cv::Mat originalImage_;
    cv::Mat resultImage_;

    QString lastInputPath_;       // 가장 최근 Load 한 파일 경로
    long    nextJobId_ = 1;
    long    lastSeenJobId_ = -1;  // 화면에 반영된 가장 최근 jobId
    long    pendingApplyJobId_ = -1;  // 결과 미리보기를 기다리는 jobId

    pipeline::Pipeline pipeline_;
};

#endif
