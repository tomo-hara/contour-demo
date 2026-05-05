#pragma once
#include <QMainWindow>
#include <QLabel>
#include <QComboBox>
#include <QSlider>
#include <QPushButton>
#include "ImageProcessor.h"

class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(QWidget* parent = nullptr);

private slots:
    void onLoadImage();
    void onSaveImage();
    void onApplyProcess();

private:
    // UI 구성
    void setupUI();
    void displayMat(const cv::Mat& mat, QLabel* target);

    // 위젯
    QLabel*      m_originalView;
    QLabel*      m_resultView;
    QComboBox*   m_processSelector;
    QSlider*     m_thresholdSlider;
    QPushButton* m_loadBtn;
    QPushButton* m_saveBtn;
    QPushButton* m_applyBtn;

    // 이미지 처리기
    ImageProcessor m_processor;
};