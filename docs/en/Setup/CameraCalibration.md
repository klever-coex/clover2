# Camera Calibration

Use the **Camera calibration** page in the Clover2 web interface to calibrate your camera. For an explanation of what the calibration service calculates and why those parameters matter, see the {doc}`camera calibration overview <../UsefulInformation/CameraCalibration>`.

## Enabling the Calibration Service

The calibration service is disabled by default (`camera_calibration.enable: false`). In {doc}`clover2-settings <RPi/DroneSettings>`, open `camera_calibration`, set `enable` to `true`, and save your changes (`Ctrl+S`). Then restart the Clover2 service with `sudo systemctl restart clover2`.

## Preparation

1. {doc}`Connect to the quadcopter <RPi/DroneConnection>` and open the Clover2 web interface. On the `Video` page, check that you can see the feed from the camera you want to calibrate.
2. Download one of the calibration patterns from the table and print it on A3 paper at 100% scale without fitting it to the page.
3. Measure one side of a square and check it against the table. Mount the sheet on a flat, rigid surface so it does not bend during capture.

| Pattern (printable A3 PDF) | Square size | Profile in the web interface |
| --- | --- | --- |
| {download}`Chessboard <@assets@/downloads/chessboard_3x5_65mm_A3.pdf>` | 65 mm | `chessboard_3x5_65mm_A3` |
| {download}`ChArUco 4×6 <@assets@/downloads/charuco_4x6_65mm_47_667mm_A3.pdf>` | 65 mm | `charuco_4x6_65mm_47_667mm_A3` |
| {download}`ChArUco 7×10 <@assets@/downloads/charuco_7x10_40mm_29_333mm_A3.pdf>` | 40 mm | `charuco_7x10_40mm_29_333mm_A3` |

## Starting Calibration

1. Open `Camera calibration` from the sidebar.
2. In `Calibration settings`, enter the `Camera namespace`. The default for the main camera is `/main_camera/camera`.
3. Under `Calibration method`, select the model that matches your lens: `Pinhole` for a conventional lens or `Fisheye` for a fisheye lens.
4. Under `Calibration pattern`, select the profile listed in the table for your printout.
5. Click `Start calibration`.

```{note}
The `CameraInfo topic` field in the `CameraInfo viewer` only controls which camera's current parameters are displayed. The `Camera namespace` field determines which camera is calibrated.
```

## Collecting Frames

1. Show the pattern to the camera. Watch the preview and the `Accepted frames` count. If the pattern is not detected, check that it is fully visible and that the image is free of glare and blur.
2. Move the pattern from the center toward the edges of the frame, tilt it in different directions, and vary its distance from the camera. During `Precalibration`, you may need more frames even after reaching the minimum count.
3. During the `Calibration` phase, watch the progress indicators for horizontal and vertical coverage, size, and tilt. When `Ready to finish calibration` appears, click `Finish calibration`.

## Checking and Applying the Result

1. Wait for `Calibration completed successfully`. In `Result`, check `Used observations` and `RMS reprojection error (px)`. The error summarizes how far the predicted pattern points are from the points detected in the images. If you are unsure about the result, repeat calibration with sharper frames and a wider range of pattern positions, angles, and distances.
2. Click `Apply to camera` and confirm that `Camera settings applied` appears. A successful calibration calculation does not by itself confirm that the camera driver accepted the parameters.