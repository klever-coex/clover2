export interface CalibrationGoal {
  camera_namespace: string;
  calibration_method: 'pinhole' | 'fisheye';
  target_config_path: string;
}

export interface CalibrationAccepted {
  goal_id: string;
}

export const CalibrationPhase = {
  PRECALIBRATION: 0,
  CALIBRATION: 1,
} as const;

export const CalibrationStage = {
  WAITING_FOR_BOARD: 0,
  BOARD_DETECTED: 1,
  SAMPLE_ACCEPTED: 3,
  DATA_SUFFICIENT: 4,
  CALIBRATING: 5,
} as const;

export interface CalibrationFeedback {
  goal_id: string;
  // Optional only for detection of older HTTP servers. Never infer the phase.
  phase?: number;
  accepted_samples: number;
  minimum_samples?: number;
  progress_x: number;
  progress_y: number;
  progress_size: number;
  progress_tilt_x: number;
  progress_tilt_y: number;
  // Only applicable in CALIBRATION; older HTTP servers omit these fields.
  minimum_progress_x?: number;
  minimum_progress_y?: number;
  minimum_progress_size?: number;
  minimum_progress_tilt_x?: number;
  minimum_progress_tilt_y?: number;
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

export function parseCameraInfo(value: unknown): CameraInfo | null {
  const record = (item: unknown): item is Record<string, unknown> =>
    typeof item === 'object' && item !== null && !Array.isArray(item);
  const uint = (item: unknown): item is number =>
    typeof item === 'number' && Number.isInteger(item) && item >= 0 && item <= 0xffffffff;
  const numbers = (item: unknown, length?: number): item is number[] =>
    Array.isArray(item) && (length === undefined || item.length === length) &&
    item.every((number) => typeof number === 'number' && Number.isFinite(number));

  if (!record(value) || !record(value.header) || !record(value.header.stamp) || !record(value.roi)) return null;
  const { header, roi } = value;
  const stamp = header.stamp as Record<string, unknown>;
  if (typeof header.frame_id !== 'string' || typeof stamp.sec !== 'number' ||
      !Number.isInteger(stamp.sec) || stamp.sec < -0x80000000 || stamp.sec > 0x7fffffff ||
      !uint(stamp.nanosec) || stamp.nanosec >= 1_000_000_000 ||
      !uint(value.width) || !uint(value.height) || typeof value.distortion_model !== 'string' ||
      !numbers(value.d) || !numbers(value.k, 9) || !numbers(value.r, 9) || !numbers(value.p, 12) ||
      !uint(value.binning_x) || !uint(value.binning_y) ||
      !uint(roi.x_offset) || !uint(roi.y_offset) || !uint(roi.width) || !uint(roi.height) ||
      typeof roi.do_rectify !== 'boolean') return null;
  return value as unknown as CameraInfo;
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
  calibration_method: 'pinhole' | 'fisheye';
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

export interface CalibrationCancelResponse {
  accepted: boolean;
  message: string;
}
