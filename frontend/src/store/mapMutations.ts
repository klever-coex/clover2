import i18n from '@/i18n/index.ts';
import { clover2Api } from '../api/clover2.ts';
import { ApiError } from '@/types/errors';
import { DEFAULT_DICTIONARY, DEFAULT_MARKER_SIZE_M } from '@/constants/defaults';
import { maxMarkerId } from '../data/dictionaries/index.ts';
import type { MarkerInfo, ModifyResult } from '@/types/map';
import type { ArUcoDictionary, MapMarker } from '@/types/marker';
import { resolvePose } from '../utils/transformUtils.ts';
import { confirmDialog } from './useConfirmStore.ts';
import { mapDirtyIds, toMapMarker } from './slices/mapSlice.ts';
import { useMapStore } from './useMapStore.ts';

export function validateSize(sizeM: number): string | null {
  if (!Number.isFinite(sizeM)) return i18n.t('map.sizeFinite');
  if (sizeM <= 0) return i18n.t('map.sizePositive');
  if (sizeM < 0.01) return i18n.t('map.sizeMin');
  return null;
}

function takenMarkerIds(): Set<number> {
  const s = useMapStore.getState();
  return new Set([
    ...Object.values(s.markers).map((m) => m.id),
    ...Object.keys(s.baseline).map(Number),
  ]);
}

function currentDictionary(): ArUcoDictionary {
  return useMapStore.getState().mapMeta?.dictionary ?? DEFAULT_DICTIONARY;
}

export function validateMarkerId(id: number): string | null {
  if (!Number.isInteger(id) || id < 0) return i18n.t('map.idInteger');
  const dict = currentDictionary();
  if (id > maxMarkerId(dict)) return i18n.t('map.idRange', { max: maxMarkerId(dict) });
  if (takenMarkerIds().has(id)) return i18n.t('map.idTaken', { id });
  return null;
}

export function suggestMarkerId(): number | null {
  const taken = takenMarkerIds();
  const max = maxMarkerId(currentDictionary());
  const next = (taken.size ? Math.max(...taken) : -1) + 1;
  if (next <= max) return next;
  for (let id = 0; id <= max; id++) {
    if (!taken.has(id)) return id;
  }
  return null;
}

function markerToInfo(m: MapMarker, ui: { positionExpr: [string, string, string]; rotationExpr: [string, string, string] } | undefined): MarkerInfo {
  const fallback = m.pose ?? { x: 0, y: 0, z: 0.01, roll: 0, pitch: 0, yaw: 0 };
  const pose = ui ? resolvePose(ui.positionExpr, ui.rotationExpr, m.id) : fallback;
  return { id: m.id, type: m.type, size: m.sizeM, marker_frame_id: m.markerFrameId, pose };
}

export function addMarker(id: number): void {
  const s = useMapStore.getState();
  const info: MarkerInfo = {
    id,
    type: 'fixed',
    size: DEFAULT_MARKER_SIZE_M,
    marker_frame_id: `${s.mapMeta?.frameId || 'map'}_aruco_${id}`,
    pose: {
      x: 0.0,
      y: 0.0,
      z: 0.0,
      roll: 0,
      pitch: 0,
      yaw: 0,
    },
  };

  s.addMarkerLocal(info);
  s.seedUiFor({ [String(id)]: toMapMarker(info) });
  s.selectMarker(String(id));
}

function deleteMarkers(ids: string[]): void {
  const s = useMapStore.getState();
  s.setMutationError(null);
  ids.forEach((id) => s.removeMarkerLocal(id));
  s.deselectAll();
}

export function deleteMarkersAfterDetach(ids: string[]): void {
  useMapStore.getState().deselectAll();
  requestAnimationFrame(() => deleteMarkers(ids));
}

export async function deleteMarkersWithConfirm(ids: string[]): Promise<void> {
  const message =
    ids.length === 1
      ? i18n.t('map.deleteConfirmOne', { id: ids[0] })
      : i18n.t('map.deleteConfirmMany', { count: ids.length });
  const confirmed = await confirmDialog({
    message,
    tone: 'danger',
    confirmLabel: i18n.t('map.delete'),
  });
  if (confirmed) deleteMarkersAfterDetach(ids);
}

export async function saveMap(): Promise<void> {
  const s = useMapStore.getState();
  if (s.saving) return;

  const deletes: Array<() => Promise<ModifyResult>> = [];
  const writes: Array<() => Promise<ModifyResult>> = [];
  for (const id of mapDirtyIds(s)) {
    const marker = s.markers[id];
    if (marker === undefined) {
      const numericId = Number(id);
      deletes.push(() => clover2Api.map.delete(numericId));
      continue;
    }
    const info = markerToInfo(marker, s.markerUi[id]);
    writes.push(() =>
      id in s.baseline ? clover2Api.map.edit(marker.id, info) : clover2Api.map.add(info),
    );
  }

  const ops = [...deletes, ...writes];
  if (ops.length === 0) return;

  s.setSaving(true);
  s.setMutationError(null);

  try {
    for (const op of ops) {
      const result = await op();
      if (!result.success) {
        throw new ApiError(result.error_message || i18n.t('common.unknownError'));
      }
    }
  } catch (error) {
    s.setMutationError(error instanceof ApiError ? error.message : String(error));
    s.setSaving(false);
    return;
  }

  s.setSaving(false);
  await s.reloadMap();
}

export async function switchMap(file: string): Promise<void> {
  const s = useMapStore.getState();
  if (s.switching || s.saving) return;
  if (file === (s.mapMeta?.file ?? '')) return;

  if (mapDirtyIds(s).length > 0) {
    const confirmed = await confirmDialog({
      message: i18n.t('map.switchDirtyConfirm'),
      tone: 'danger',
      confirmLabel: i18n.t('map.switch'),
    });
    if (!confirmed) return;
  }

  s.setMutationError(null);
  s.setSwitching(true);

  try {
    const result = await clover2Api.map.setActive(file);
    if (!result.success) {
      throw new ApiError(result.error_message || i18n.t('common.unknownError'));
    }
  } catch (error) {
    const st = useMapStore.getState();
    st.setMutationError(error instanceof ApiError ? error.message : String(error));
    st.setSwitching(false);
    return;
  }

  const st = useMapStore.getState();
  st.resetMapState();
  st.setSwitching(false);
  await st.reloadMap();
}

/** Resyncs the editor when another client switches the active map. */
export async function syncExternalMapUpdate(): Promise<void> {
  const s = useMapStore.getState();
  if (s.switching || s.saving) return; // own mutations already handle the reload

  let file: string;
  try {
    file = (await clover2Api.map.get()).file ?? '';
  } catch {
    return; // best-effort sync; manual reload still works
  }

  const current = useMapStore.getState();
  if (current.switching || current.saving) return;
  if (file === (current.mapMeta?.file ?? '')) return; // marker-level update, not a switch

  current.resetMapState();
  await current.reloadMap();
}

