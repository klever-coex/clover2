import { useCallback, useEffect, useMemo, useState } from 'react';
import type { FormEvent } from 'react';
import { useTranslation } from 'react-i18next';
import { AlertCircle, CheckCircle2, Play, Square } from 'lucide-react';

import { clover2Api } from '@/api/clover2.ts';
import { MseVideoStream } from '@/components/video/MseVideoStream.tsx';
import { Button } from '@/components/ui/button';
import { Card, CardContent, CardHeader, CardTitle } from '@/components/ui/card';
import { Input } from '@/components/ui/input';
import { Label } from '@/components/ui/label';
import {
  Select, SelectContent, SelectItem, SelectTrigger, SelectValue,
} from '@/components/ui/select';
import { EmptyState } from '@/components/common/EmptyState.tsx';
import { ErrorState } from '@/components/common/ErrorState.tsx';
import { LoadingState } from '@/components/common/LoadingState.tsx';
import { isVideoTopic } from '@/utils/videoStream.ts';
import type { CalibrationStatus } from '@/types/calibration.ts';
import { useRosStore } from '@/store/useRosStore';
import { usePageHeader } from '@/store/usePageHeader';
import type { TranslationKey } from '@/i18n/index.ts';
import { CameraInfoPanel } from './CameraInfoPanel.tsx';

const POLL_INTERVAL_MS = 1_000;
const PROGRESS_FIELDS = [
  ['progressX', 'progress_x'],
  ['progressY', 'progress_y'],
  ['progressSize', 'progress_size'],
  ['progressTiltX', 'progress_tilt_x'],
  ['progressTiltY', 'progress_tilt_y'],
] as const;
const STAGE_KEYS: Record<number, TranslationKey> = {
  0: 'calibration.stage0',
  1: 'calibration.stage1',
  3: 'calibration.stage3',
  4: 'calibration.stage4',
  5: 'calibration.stage5',
};
const STATE_KEYS: Record<CalibrationStatus['state'], TranslationKey> = {
  active: 'calibration.stateActive',
  succeeded: 'calibration.stateSucceeded',
  failed: 'calibration.stateFailed',
  canceled: 'calibration.stateCanceled',
  unknown: 'calibration.stateUnknown',
};

function ProgressMetric({ label, value }: { label: string; value: number }) {
  const percent = Math.max(0, Math.min(100, value * 100));
  return (
    <div className="space-y-1">
      <div className="flex justify-between text-xs"><span>{label}</span><span>{percent.toFixed(0)}%</span></div>
      <div className="h-2 overflow-hidden rounded-full bg-muted"><div className="h-full rounded-full bg-primary transition-[width]" style={{ width: `${percent}%` }} /></div>
    </div>
  );
}

export function CalibrationPage() {
  const { t } = useTranslation();
  const topics = useRosStore((s) => s.topics);
  const reloadTopics = useRosStore((s) => s.reloadTopics);
  const [cameraNamespace, setCameraNamespace] = useState('/main_camera/camera');
  const [cameraTopic, setCameraTopic] = useState('');
  const [method, setMethod] = useState<'pinhole' | 'fisheye'>('pinhole');
  const [targetPath, setTargetPath] = useState('');
  const [imageTopic, setImageTopic] = useState('');
  const [sessions, setSessions] = useState<CalibrationStatus[]>([]);
  const [completedSessions, setCompletedSessions] = useState<CalibrationStatus[]>([]);
  const [selectedId, setSelectedId] = useState<string | null>(null);
  const [selectedStatus, setSelectedStatus] = useState<CalibrationStatus | null>(null);
  const [loading, setLoading] = useState(true);
  const [submitting, setSubmitting] = useState(false);
  const [finishing, setFinishing] = useState(false);
  const [applying, setApplying] = useState(false);
  const [applyResult, setApplyResult] = useState<{
    sessionId: string;
    success: boolean;
    message: string;
  } | null>(null);
  const [refreshError, setRefreshError] = useState<string | null>(null);
  const [operationError, setOperationError] = useState<string | null>(null);
  const [notice, setNotice] = useState<string | null>(null);

  usePageHeader([{ label: t('sidebar.calibration') }]);

  const imageTopics = useMemo(() => topics.filter((topic) => isVideoTopic(topic.type)), [topics]);
  const cameraTopics = useMemo(() => topics.filter((topic) => topic.type === 'sensor_msgs/msg/CameraInfo'), [topics]);

  useEffect(() => { void reloadTopics(); }, [reloadTopics]);
  useEffect(() => {
    if (!imageTopics.some((topic) => topic.name === imageTopic)) setImageTopic(imageTopics[0]?.name ?? '');
  }, [imageTopics, imageTopic]);

  const refresh = useCallback(async () => {
    try {
      const listed = await clover2Api.calibration.sessions();
      const active = listed.filter((session) => session.state === 'active');
      const completed = listed.filter((session) => session.state !== 'active');
      setSessions(active);
      setCompletedSessions(completed);
      if (selectedId !== null) {
        try {
          const status = await clover2Api.calibration.status(selectedId);
          setSelectedStatus(status);
        } catch (statusError) {
          if (active.some((session) => session.goal_id === selectedId) ||
              completed.some((session) => session.goal_id === selectedId)) throw statusError;
        }
      }
      setRefreshError(null);
    } catch (requestError) {
      setRefreshError(requestError instanceof Error ? requestError.message : t('calibration.requestError'));
    } finally {
      setLoading(false);
    }
  }, [selectedId, t]);

  useEffect(() => {
    void refresh();
    const timer = window.setInterval(() => void refresh(), POLL_INTERVAL_MS);
    return () => window.clearInterval(timer);
  }, [refresh]);

  const selected = sessions.find((session) => session.goal_id === selectedId) ??
    completedSessions.find((session) => session.goal_id === selectedId) ?? selectedStatus;

  const start = async (event: FormEvent<HTMLFormElement>) => {
    event.preventDefault();
    setSubmitting(true);
    setOperationError(null);
    setNotice(null);
    try {
      const accepted = await clover2Api.calibration.start({
        camera_namespace: cameraNamespace,
        calibration_method: method,
        target_config_path: targetPath,
      });
      setSelectedId(accepted.goal_id);
      setNotice(accepted.goal_id);
      await refresh();
    } catch (requestError) {
      setOperationError(requestError instanceof Error ? requestError.message : t('calibration.requestError'));
    } finally {
      setSubmitting(false);
    }
  };

  const finish = async () => {
    if (selectedId === null) return;
    setFinishing(true);
    setOperationError(null);
    setNotice(null);
    try {
      const response = await clover2Api.calibration.finish(selectedId);
      setNotice(response.message || (response.accepted ? t('calibration.finishAccepted') : ''));
      await refresh();
    } catch (requestError) {
      setOperationError(requestError instanceof Error ? requestError.message : t('calibration.requestError'));
    } finally {
      setFinishing(false);
    }
  };

  const apply = async () => {
    if (selectedId === null) return;
    const sessionId = selectedId;
    setApplying(true);
    setApplyResult(null);
    setOperationError(null);
    setNotice(null);
    try {
      const response = await clover2Api.calibration.apply(sessionId);
      setApplyResult({ sessionId, success: response.success, message: response.status_message });
    } catch (requestError) {
      setApplyResult({
        sessionId,
        success: false,
        message: requestError instanceof Error ? requestError.message : t('calibration.requestError'),
      });
    } finally {
      setApplying(false);
    }
  };

  if (loading && sessions.length === 0 && completedSessions.length === 0 && selectedStatus === null) return <LoadingState variant="centered" />;

  return (
    <div className="flex min-h-full flex-col gap-4 p-6 xl:h-full xl:min-h-0 xl:overflow-hidden">
      {refreshError !== null && <ErrorState message={refreshError} onRetry={() => void refresh()} />}
      {operationError !== null && <ErrorState message={operationError} />}
      {notice !== null && <p role="status" className="rounded-panel border border-border bg-card p-3 text-sm">{notice}</p>}
      <div className="grid gap-4 xl:min-h-0 xl:flex-1 xl:grid-cols-[minmax(300px,0.85fr)_minmax(0,1.5fr)]">
        <section aria-label={t('calibration.settingsColumn')} tabIndex={0} className="min-w-0 space-y-4 xl:min-h-0 xl:overflow-y-auto xl:overscroll-contain xl:pr-2">
          <Card>
            <CardHeader><CardTitle>{t('calibration.camera')}</CardTitle></CardHeader>
            <CardContent className="space-y-3">
              <div className="space-y-2">
                <Label htmlFor="camera-info-topic">{t('calibration.cameraInfoTopic')}</Label>
                <Select value={cameraTopic} onValueChange={setCameraTopic} onOpenChange={(open) => { if (open) void reloadTopics(); }}>
                  <SelectTrigger id="camera-info-topic" className="w-full"><SelectValue placeholder={t('calibration.selectCamera')} /></SelectTrigger>
                  <SelectContent>
                    {cameraTopic && !cameraTopics.some((topic) => topic.name === cameraTopic) && <SelectItem value={cameraTopic}>{cameraTopic}</SelectItem>}
                    {cameraTopics.map((topic) => <SelectItem key={topic.name} value={topic.name}>{topic.name}</SelectItem>)}
                    {cameraTopics.length === 0 && <p className="p-2 text-sm text-muted-foreground">{t('calibration.noCameraInfoTopics')}</p>}
                  </SelectContent>
                </Select>
                <p className="text-xs text-muted-foreground">{t('calibration.cameraPreviewHint')}</p>
              </div>
              {cameraTopic && <CameraInfoPanel key={cameraTopic} topic={cameraTopic} />}
            </CardContent>
          </Card>
          <Card>
            <CardHeader><CardTitle>{t('calibration.settings')}</CardTitle></CardHeader>
            <CardContent>
              <form id="calibration-settings" className="space-y-4" onSubmit={(event) => void start(event)}>
                <div className="space-y-2"><Label htmlFor="camera-namespace">{t('calibration.cameraNamespace')}</Label><Input id="camera-namespace" required value={cameraNamespace} onChange={(event) => setCameraNamespace(event.target.value)} /></div>
                <div className="space-y-2"><Label>{t('calibration.method')}</Label><Select value={method} onValueChange={(value) => { if (value === 'pinhole' || value === 'fisheye') setMethod(value); }}><SelectTrigger className="w-full"><SelectValue /></SelectTrigger><SelectContent><SelectItem value="pinhole">{t('calibration.pinhole')}</SelectItem><SelectItem value="fisheye">{t('calibration.fisheye')}</SelectItem></SelectContent></Select></div>
                <div className="space-y-2"><Label htmlFor="target-path">{t('calibration.targetPath')}</Label><Input id="target-path" required value={targetPath} onChange={(event) => setTargetPath(event.target.value)} placeholder="/absolute/path/to/target.json" /></div>
                <Button type="submit" disabled={submitting} className="w-full"><Play />{submitting ? t('calibration.starting') : t('calibration.start')}</Button>
              </form>
            </CardContent>
          </Card>
          <Card>
            <CardHeader><CardTitle>{t('calibration.sessions')}</CardTitle></CardHeader>
            <CardContent className="space-y-2">
              {sessions.length === 0 ? <EmptyState message={t('calibration.noSessions')} /> : sessions.map((session) => (
                <button key={session.goal_id} type="button" onClick={() => { setSelectedId(session.goal_id); setSelectedStatus(session); }} className={`w-full rounded-row border p-3 text-left font-mono text-xs break-all hover:bg-muted ${session.goal_id === selectedId ? 'border-primary bg-muted' : 'border-border'}`}>{session.goal_id}</button>
              ))}
            </CardContent>
          </Card>
          <Card>
            <CardHeader><CardTitle>{t('calibration.completedSessions')}</CardTitle></CardHeader>
            <CardContent className="space-y-2">
              {completedSessions.length === 0 ? <EmptyState message={t('calibration.noCompletedSessions')} /> : completedSessions.map((session) => (
                <button key={session.goal_id} type="button" onClick={() => { setSelectedId(session.goal_id); setSelectedStatus(session); }} className={`w-full rounded-row border p-3 text-left font-mono text-xs break-all hover:bg-muted ${session.goal_id === selectedId ? 'border-primary bg-muted' : 'border-border'}`}>
                  <span className="block">{session.goal_id}</span>
                  <span className="mt-1 block font-sans text-muted-foreground">{t(STATE_KEYS[session.state])}</span>
                </button>
              ))}
            </CardContent>
          </Card>
        </section>

        <section aria-label={t('calibration.resultsColumn')} tabIndex={0} className="min-w-0 space-y-4 xl:min-h-0 xl:overflow-y-auto xl:overscroll-contain xl:pr-2">
          <Card>
            <CardHeader><CardTitle>{t('calibration.imageTopic')}</CardTitle></CardHeader>
            <CardContent className="space-y-3">
              {imageTopics.length === 0 ? <EmptyState message={t('calibration.noImageTopics')} /> : <Select value={imageTopic} onValueChange={setImageTopic}><SelectTrigger className="w-full"><SelectValue placeholder={t('calibration.selectTopic')} /></SelectTrigger><SelectContent>{imageTopics.map((topic) => <SelectItem key={topic.name} value={topic.name}>{topic.name}</SelectItem>)}</SelectContent></Select>}
              <div className="h-[30vh] min-h-48 overflow-hidden rounded-panel border border-border bg-background">
                {imageTopic ? <MseVideoStream key={imageTopic} topicName={imageTopic} /> : <div className="flex h-full items-center justify-center"><EmptyState message={t('calibration.selectTopic')} /></div>}
              </div>
            </CardContent>
          </Card>

          {selected && <Card>
            <CardHeader><CardTitle className="flex items-center gap-2">{selected.state === 'succeeded' ? <CheckCircle2 className="size-4 text-green-500" /> : selected.state === 'failed' ? <AlertCircle className="size-4 text-destructive" /> : null}{t(STATE_KEYS[selected.state])}</CardTitle></CardHeader>
            <CardContent className="space-y-4">
              <div className="font-mono text-xs break-all">{selected.goal_id}</div>
              <div className="text-xs text-muted-foreground">{selected.camera_namespace}</div>
              {selected.feedback && <>
                <div className="text-sm font-medium">{t('calibration.stage')}: {t(STAGE_KEYS[selected.feedback.stage] ?? 'calibration.stateUnknown')}</div>
                <p className="text-sm text-muted-foreground">{selected.feedback.hint}</p>
                <p className="text-sm">{t('calibration.samples')}: {selected.feedback.accepted_samples}</p>
                <div className="grid gap-3 sm:grid-cols-2">{PROGRESS_FIELDS.map(([label, field]) => <ProgressMetric key={field} label={t(`calibration.${label}` as TranslationKey)} value={selected.feedback![field]} />)}</div>
                <p className="text-sm">{selected.feedback.data_sufficient ? t('calibration.dataSufficient') : t('calibration.dataInsufficient')}</p>
                {selected.state === 'active' && <Button onClick={() => void finish()} disabled={finishing || !selected.feedback.data_sufficient}><Square />{finishing ? t('calibration.finishing') : t('calibration.finish')}</Button>}
              </>}
              {selected.result && <div className="space-y-3 border-t border-border pt-4">
                <h3 className="font-medium">{t('calibration.result')}</h3>
                <p className="text-sm">{selected.result.success ? t('calibration.success') : t('calibration.failure')}</p>
                {selected.result.message && <p className="text-sm text-muted-foreground">{selected.result.message}</p>}
                <dl className="grid grid-cols-2 gap-2 text-sm"><dt>{t('calibration.rms')}</dt><dd>{selected.result.rms_reprojection_error}</dd><dt>{t('calibration.observations')}</dt><dd>{selected.result.used_observations}</dd></dl>
                <details><summary className="cursor-pointer text-sm font-medium">{t('calibration.cameraInfo')}</summary><pre className="mt-2 overflow-x-auto rounded-lg bg-muted p-3 text-xs">{JSON.stringify(selected.result.camera_info, null, 2)}</pre></details>
                {selected.state === 'succeeded' && selected.result.success && <Button onClick={() => void apply()} disabled={applying}><CheckCircle2 />{applying ? t('calibration.applying') : t('calibration.apply')}</Button>}
                {applyResult?.sessionId === selected.goal_id && <div
                  role={applyResult.success ? 'status' : 'alert'}
                  className={`flex items-start gap-2 rounded-panel border p-3 text-sm ${applyResult.success ? 'border-green-500/40 bg-green-500/10 text-green-700 dark:text-green-400' : 'border-destructive/40 bg-destructive/10 text-destructive'}`}
                >
                  {applyResult.success ? <CheckCircle2 className="mt-0.5 size-4 shrink-0" /> : <AlertCircle className="mt-0.5 size-4 shrink-0" />}
                  <div className="space-y-1">
                    <p className="font-medium">{t(applyResult.success ? 'calibration.applySuccess' : 'calibration.applyFailure')}</p>
                    {applyResult.message && <p className="break-words">{applyResult.message}</p>}
                  </div>
                </div>}
              </div>}
            </CardContent>
          </Card>}
        </section>
      </div>
    </div>
  );
}