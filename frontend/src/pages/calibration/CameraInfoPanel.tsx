import { useEffect, useState } from 'react';
import { useTranslation } from 'react-i18next';

import { clover2Api } from '@/api/clover2.ts';
import { Button } from '@/components/ui/button';
import { parseCameraInfo } from '@/types/calibration.ts';
import type { CameraInfo } from '@/types/calibration.ts';

const STALE_TIMEOUT_MS = 5_000;

function Matrix({ name, values, columns }: { name: string; values: number[]; columns: number }) {
  return <div className="space-y-1">
    <p className="font-medium">{name}</p>
    <pre className="overflow-auto rounded-lg bg-muted p-2 text-xs">{
      Array.from({ length: Math.ceil(values.length / columns) }, (_, row) =>
        values.slice(row * columns, (row + 1) * columns).map((value) => value.toPrecision(7)).join('  '),
      ).join('\n')
    }</pre>
  </div>;
}

// The parent keys this component by topic, so data from another camera is never reused.
export function CameraInfoPanel({ topic }: { topic: string }) {
  const { t } = useTranslation();
  const [info, setInfo] = useState<CameraInfo | null>(null);
  const [stale, setStale] = useState(false);
  const [error, setError] = useState<string | null>(null);
  const [attempt, setAttempt] = useState(0);

  useEffect(() => {
    let active = true;
    let staleTimer: ReturnType<typeof setTimeout> | undefined;
    const subscription = clover2Api.topics.subscribe(topic, {
      onMessage: (message) => {
        if (!active) return;
        const parsed = parseCameraInfo(message);
        if (parsed === null) {
          setError(t('calibration.invalidCameraInfo'));
          setStale(true);
          return;
        }
        setInfo(parsed);
        setError(null);
        setStale(false);
        clearTimeout(staleTimer);
        staleTimer = setTimeout(() => { if (active) setStale(true); }, STALE_TIMEOUT_MS);
      },
      onError: (requestError) => {
        if (!active) return;
        setError(requestError.message);
        setStale(true);
      },
      onClose: () => {
        if (!active) return;
        setError(t('calibration.cameraInfoDisconnected'));
        setStale(true);
      },
    });
    return () => {
      active = false;
      clearTimeout(staleTimer);
      subscription.close();
    };
  }, [topic, attempt, t]);

  return <div className="space-y-3 border-t border-border pt-3 text-sm">
    <h3 className="font-medium">{t('calibration.currentCameraInfo')}</h3>
    <p role="status" className={stale ? 'text-amber-600 dark:text-amber-400' : 'text-muted-foreground'}>
      {stale ? t('calibration.cameraInfoStale') : info ? t('calibration.cameraInfoReceived') : t('calibration.cameraInfoWaiting')}
    </p>
    {error !== null && <div className="space-y-2">
      <p role="alert" className="break-words text-destructive">{error}</p>
      <Button type="button" size="sm" variant="outline" onClick={() => {
        setError(null);
        setStale(true);
        setAttempt((value) => value + 1);
      }}>{t('common.retry')}</Button>
    </div>}
    {info !== null && <>
      <dl className="grid grid-cols-[auto_minmax(0,1fr)] gap-x-3 gap-y-1">
        <dt>{t('calibration.resolution')}</dt><dd>{info.width} × {info.height}</dd>
        <dt>frame_id</dt><dd className="break-all font-mono text-xs">{info.header.frame_id || '—'}</dd>
        <dt>{t('calibration.distortionModel')}</dt><dd className="break-all">{info.distortion_model || '—'}</dd>
      </dl>
      <details className="space-y-3">
        <summary className="cursor-pointer font-medium">{t('calibration.cameraInfoDetails')}</summary>
        <Matrix name="D" values={info.d} columns={Math.max(1, info.d.length)} />
        <Matrix name="K" values={info.k} columns={3} />
        <Matrix name="R" values={info.r} columns={3} />
        <Matrix name="P" values={info.p} columns={4} />
        <details>
          <summary className="cursor-pointer">{t('calibration.cameraInfoJson')}</summary>
          <pre className="mt-2 overflow-x-auto rounded-lg bg-muted p-3 text-xs">{JSON.stringify(info, null, 2)}</pre>
        </details>
      </details>
    </>}
  </div>;
}
