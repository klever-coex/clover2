export interface CalibrationGoal {
  camera_namespace: string;
  calibration_method: 'pinhole' | 'fisheye';
  target_config_path: string;
}

export interface CalibrationAccepted {
  goal_id: string;
}

export interface CalibrationFeedback {
  goal_id: string;
  accepted_samples: number;
  progress_x: number;
  progress_y: number;
  progress_size: number;
  progress_tilt_x: number;
  progress_tilt_y: number;
  data_sufficient: boolean;
  stage: number;
  hint: string;
}

export interface CameraInfo {
  header: { stamp: { sec: number; nanosec: number }; frame_id: string };
  height: number;
  width: number;
  distortion_model: string;
  d: number[];
  k: number[];
  r: number[];
  p: number[];
  binning_x: number;
  binning_y: number;
  roi: {
    x_offset: number;
    y_offset: number;
    height: number;
    width: number;
    do_rectify: boolean;
  };
}

export interface CalibrationResult {
  success: boolean;
  camera_info: CameraInfo;
  rms_reprojection_error: number;
  used_observations: number;
  message: string;
}

export type CalibrationState = 'active' | 'succeeded' | 'failed' | 'canceled' | 'unknown';

export interface CalibrationStatus {
  goal_id: string;
  camera_namespace: string;
  state: CalibrationState;
  feedback: CalibrationFeedback | null;
  result: CalibrationResult | null;
}

export interface CalibrationApplyResponse {
  success: boolean;
  status_message: string;
}

export interface CalibrationFinishResponse {
  accepted: boolean;
  message: string;
}