// Wire types of the clover2_http map_server plugin (data/*.hpp).

export interface MarkerPose {
  x: number;
  y: number;
  z: number;
  roll: number;
  pitch: number;
  yaw: number;
}

export interface MarkerInfo {
  id: number;
  type: string;
  size: number;
  marker_frame_id: string;
  /** Present only for fixed markers. */
  pose?: MarkerPose;
}

export interface MapInfo {
  valid: boolean;
  file: string;
  frame_id: string;
  dictionary: string;
  count: number;
  markers: MarkerInfo[];
}

export interface MapEntry {
  file: string;
  frame_id: string;
  dictionary: string;
  marker_count: number;
  valid: boolean;
  error: string;
}

export interface MapList {
  active_file: string;
  maps: MapEntry[];
}

export interface ModifyResult {
  success: boolean;
  error_message: string;
}
