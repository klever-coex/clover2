cmake_minimum_required(VERSION 3.8)
project(clover2_camera_utils)

if(CMAKE_COMPILER_IS_GNUCXX OR CMAKE_CXX_COMPILER_ID MATCHES "Clang")
  add_compile_options(-Wall -Wextra -Wpedantic)
endif()

find_package(ament_cmake REQUIRED)
find_package(ament_cmake_auto REQUIRED)
find_package(OpenCV REQUIRED COMPONENTS core calib3d imgproc)

ament_auto_find_build_dependencies()

ament_auto_add_library(${PROJECT_NAME} SHARED DIRECTORY src)
target_link_libraries(${PROJECT_NAME} ${OpenCV_LIBS})
ament_export_dependencies(OpenCV)

if(BUILD_TESTING)
  find_package(ament_cmake_gtest REQUIRED)
  find_package(cv_bridge REQUIRED)
  
  file(GLOB test_source RELATIVE ${CMAKE_CURRENT_SOURCE_DIR} "test/*.cpp")
  ament_auto_add_gtest(test_${PROJECT_NAME} ${test_source})

  ament_target_dependencies(test_${PROJECT_NAME} cv_bridge)
  target_link_libraries(test_${PROJECT_NAME} ${PROJECT_NAME} ${OpenCV_LIBS})
endif()

ament_auto_package(USE_SCOPED_HEADER_INSTALL_DIR)
