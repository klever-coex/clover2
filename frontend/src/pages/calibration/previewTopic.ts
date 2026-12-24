export function calibrationPreviewTopic(
  topics: readonly { name: string }[],
  cameraNamespace?: string,
  debugGoalId?: string,
): string {
  if (!cameraNamespace) return topics[0]?.name ?? '';

  const camera = `/${cameraNamespace.replace(/^\/+|\/+$/g, '')}`;
  if (debugGoalId) {
    const suffix = `/output${camera}/id_${debugGoalId.replaceAll('-', '')}/debug`;
    const debugTopics = topics.filter(({ name }) => name.endsWith(suffix));
    const debug = debugTopics.find(({ name }) => name === `/camera_calibration${suffix}`) ??
      (debugTopics.length === 1 ? debugTopics[0] : undefined);
    if (debug) return debug.name;
  }

  return topics.find(({ name }) => name === `${camera}/image_raw`)?.name ?? '';
}
