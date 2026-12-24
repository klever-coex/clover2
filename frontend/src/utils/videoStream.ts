import { VIDEO_SERVER_PORT } from '../constants/ros.ts';

export const VIDEO_IMAGE_TYPES = [
  'sensor_msgs/msg/Image',
  'sensor_msgs/msg/CompressedImage',
];

export function isVideoTopic(type: string): boolean {
  return VIDEO_IMAGE_TYPES.includes(type);
}

export type VideoQosProfile = 'sensor_data';

export function videoStreamUrl(
  topicName: string,
  codec: 'h264' | 'vp8' | 'vp9' = 'vp8',
  qosProfile?: VideoQosProfile,
): string {
  const { protocol, hostname } = window.location;
  // The video server expects the slashes in ROS topic names unescaped.
  const qosQuery = qosProfile === undefined ? '' : `&qos_profile=${qosProfile}`;
  return `${protocol}//${hostname}:${VIDEO_SERVER_PORT}/stream?topic=${topicName}&type=${codec}${qosQuery}`;
}
