import type {
  CalibrationAccepted,
  CalibrationApplyResponse,
  CalibrationCancelResponse,
  CalibrationFinishResponse,
  CalibrationGoal,
  CalibrationStatus,
} from '@/types/calibration.ts';
import type { HttpCall } from '../core.ts';

const SESSIONS_PATH = '/api/camera/calibration/sessions';

export interface CalibrationEndpoints {
  configs(): Promise<string[]>;
  sessions(): Promise<CalibrationStatus[]>;
  status(id: string): Promise<CalibrationStatus>;
  start(goal: CalibrationGoal): Promise<CalibrationAccepted>;
  finish(id: string): Promise<CalibrationFinishResponse>;
  apply(id: string): Promise<CalibrationApplyResponse>;
  cancel(id: string): Promise<CalibrationCancelResponse>;
}

export function createCalibrationEndpoints(http: HttpCall): CalibrationEndpoints {
  return {
    configs: () => http<string[]>('/api/camera/calibration/configs'),
    sessions: () => http<CalibrationStatus[]>(SESSIONS_PATH),
    status: (id) => http<CalibrationStatus>(`${SESSIONS_PATH}/${encodeURIComponent(id)}`),
    start: (goal) => http<CalibrationAccepted>(SESSIONS_PATH, { method: 'POST', body: goal }),
    finish: (id) => http<CalibrationFinishResponse>(`${SESSIONS_PATH}/${encodeURIComponent(id)}/finish`, {
      method: 'POST',
      timeoutMs: 25_000,
    }),
    apply: (id) => http<CalibrationApplyResponse>(`${SESSIONS_PATH}/${encodeURIComponent(id)}/apply`, {
      method: 'POST',
      timeoutMs: 25_000,
    }),
    cancel: (id) => http<CalibrationCancelResponse>(`${SESSIONS_PATH}/${encodeURIComponent(id)}/cancel`, {
      method: 'POST',
    }),
  };
}
