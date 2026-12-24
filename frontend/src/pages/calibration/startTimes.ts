const STORAGE_KEY = 'clover2.calibration.startTimes';
const MAX_SAVED_STARTS = 100;

export function loadStartTimes(): Record<string, number> {
  try {
    const stored: unknown = JSON.parse(localStorage.getItem(STORAGE_KEY) ?? '{}');
    if (stored === null || typeof stored !== 'object' || Array.isArray(stored)) return {};
    return Object.fromEntries(Object.entries(stored).filter(([, value]) =>
      typeof value === 'number' && Number.isFinite(new Date(value).getTime()),
    ));
  } catch {
    return {};
  }
}

export function saveStartTime(goalId: string, timestamp: number): void {
  try {
    const entries = Object.entries({ ...loadStartTimes(), [goalId]: timestamp });
    const latest = entries.sort(([, a], [, b]) => b - a).slice(0, MAX_SAVED_STARTS);
    localStorage.setItem(STORAGE_KEY, JSON.stringify(Object.fromEntries(latest)));
  } catch {
    // The page still keeps the time in memory when storage is unavailable.
  }
}

export function formatStartTime(timestamp: number, locale?: string, now = new Date()): string {
  const started = new Date(timestamp);
  const isToday = started.toDateString() === now.toDateString();
  return new Intl.DateTimeFormat(locale, {
    timeStyle: 'medium',
    dateStyle: isToday ? undefined : 'medium',
  }).format(started);
}
