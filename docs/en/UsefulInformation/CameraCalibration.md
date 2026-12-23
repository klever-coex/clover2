# Camera Calibration

## Why Calibrate a Camera?

Imagine a downward-facing camera on a quadcopter sees an ArUco marker on the floor. The software correctly reads the marker ID but gets the distance wrong. Why?

Recognizing the marker means reading its pattern. Estimating distance means relating its size in the image to its actual size. At the same distance, the same marker can cover a different number of pixels with different lenses. A lens can also distort the image: for example, a straight line may appear curved near the edge of the frame. If the software does not account for these effects, its distance estimate can be wrong even when the marker is clearly visible.

## What Is Camera Calibration?

**Camera calibration** determines the parameters that describe how points in space are projected onto an image. For a single camera, calibration typically estimates:

- **Camera intrinsics** — the focal lengths in pixels, which set the scale of the projection, and the coordinates of the principal point, where the optical axis intersects the image plane. The principal point is usually near the center of the image, but need not coincide with it.
- **Distortion coefficients** — parameters that describe how the lens shifts image points away from their ideal projected positions. Distortion is often more noticeable near the edges of the frame.

Calibration uses images of a pattern with known geometry, such as a chessboard with squares of a known size. Place the calibration pattern in different parts of the frame and capture it from different angles. The software detects the corners of the squares and adjusts the camera parameters so that the predicted positions of the corners are as close as possible to the observed positions.

## The Clover2 Camera Calibration Service

To use the Clover2 camera calibration service, open **Camera calibration** in the web interface. On this page, you can specify the camera, select a calibration pattern, and start calibration.

The service detects the pattern in the frames and uses the collected observations to calculate the camera parameters. Once calibration finishes, you can review the result and apply the parameters from the same page.

For step-by-step instructions, see the {doc}`camera calibration guide <../Setup/CameraCalibration>`.

## Things to Keep in Mind

- The parameters must match the camera, lens, and capture mode. Check the calibration after replacing the lens or changing the focus. Do not reuse the original parameters without checking them if you change the resolution or crop the image: the coordinates are expressed in pixels.
- Calibration describes the geometry of the image. It does not fix motion blur or poor lighting, and it does not determine where the camera is mounted on the quadcopter or how it is oriented. That is a separate setup step.