#ifndef MAIN_WINDOW_H
#define MAIN_WINDOW_H

#include <QMainWindow>
#include <opencv2/core.hpp>

class QLabel;
class QPushButton;
class QComboBox;
class QSlider;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget* parent = nullptr);

private:
    void onLoad();
    void onApply();
    void onSave();
    void onThresholdChanged(int value);

    void displayOriginal();
    void displayResult();
    void setLabelImage(QLabel* label, const cv::Mat& mat);

    QLabel* originalLabel_ = nullptr;
    QLabel* resultLabel_ = nullptr;
    QLabel* thresholdValueLabel_ = nullptr;
    QPushButton* loadButton_ = nullptr;
    QPushButton* applyButton_ = nullptr;
    QPushButton* saveButton_ = nullptr;
    QComboBox* opCombo_ = nullptr;
    QSlider* thresholdSlider_ = nullptr;

    cv::Mat originalImage_;
    cv::Mat resultImage_;
};

#endif
