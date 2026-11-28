import { MUTATION_TIMEOUT_MS } from '../../constants/ros.ts';
import type { MapInfo, MapList, MarkerInfo, ModifyResult } from '@/types/map';
import type { HttpCall } from '../core.ts';

export interface MapEndpoints {
  get(): Promise<MapInfo>;
  list(): Promise<MapList>;
  setActive(file: string): Promise<ModifyResult>;
  add(marker: MarkerInfo): Promise<ModifyResult>;
  edit(id: number, marker: MarkerInfo): Promise<ModifyResult>;
  delete(id: number): Promise<ModifyResult>;
}

export function createMapEndpoints(http: HttpCall): MapEndpoints {
  return {
    get: () => http<MapInfo>('/api/map', { capabilities: ['map'] }),

    list: () => http<MapList>('/api/maps', { capabilities: ['map'] }),

    setActive: (file) =>
      http<ModifyResult>('/api/map/active', {
        capabilities: ['map'],
        method: 'POST',
        body: { file },
        timeoutMs: MUTATION_TIMEOUT_MS,
      }),

    add: (marker) =>
      http<ModifyResult>('/api/map/marker', {
        capabilities: ['map'],
        method: 'POST',
        body: marker,
        timeoutMs: MUTATION_TIMEOUT_MS,
      }),

    edit: (id, marker) =>
      http<ModifyResult>(`/api/map/marker/-/${id}`, {
        capabilities: ['map'],
        method: 'PUT',
        body: marker,
        timeoutMs: MUTATION_TIMEOUT_MS,
      }),

    delete: (id) =>
      http<ModifyResult>(`/api/map/marker/-/${id}`, {
        capabilities: ['map'],
        method: 'DELETE',
        timeoutMs: MUTATION_TIMEOUT_MS,
      }),
  };
}
