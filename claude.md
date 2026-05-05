# ImageProcessor

## 환경
- macOS M1 (arm64) / C++98 / Qt6 / OpenCV 4.13 / CMake 3.20+
- Homebrew 경로: `/opt/homebrew`

## 구조
- `src/ImageProcessor` : OpenCV 처리 로직 (Qt 의존 금지)
- `src/MainWindow` : Qt GUI, cv::Mat → QPixmap 변환만 담당

## 빌드
```bash
rm -rf build && mkdir build && cd build
cmake .. -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES=arm64
cmake --build . -j$(sysctl -n hw.logicalcpu)
```

## 규칙
- CMakeLists.txt : BOM 없는 UTF-8, ASCII 특수문자만 사용
- Qt 시그널/슬롯 : 함수 포인터 방식만 사용
- CMake 에러 시 : `rm -rf build` 후 재시도

## TODO
- [ ] 커스텀 커널 입력
- [ ] 히스토그램 뷰
- [ ] 실시간 미리보기
- [ ] 처리 체인 / 배치 처리