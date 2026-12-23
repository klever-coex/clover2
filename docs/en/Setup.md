# Setup Guide

```{toctree}
:titlesonly:
:maxdepth: 2
:hidden:

Setup/QGC
Setup/RPi
Setup/CameraCalibration
```

Before your first flight with the quadcopter, you must configure the flight controller and the onboard Raspberry Pi.

## Configuring the Flight Controller

To set up the {doc}`flight controller <Setup/QGC>`>, use the QGroundControl application. During this process, you will:
* Install the firmware.
* Calibrate sensors.
* Configure control peripherals and flight modes.
* Define power parameters.

## Configuring the Raspberry Pi

* First, flash the system image onto a memory card for the {doc}`Raspberry Pi <Setup/RPi>`. 
* Once powered, connect to the Raspberry Pi via Web IDE or SSH.
* Finally, prepare your ArUco marker map and use `clover2-settings` to configure the camera, navigation system, and other essential components.

## Calibrating the Camera

If the quadcopter uses images to estimate distances or determine its position, {doc}`calibrate the camera <Setup/CameraCalibration>` in the Clover2 web interface.
