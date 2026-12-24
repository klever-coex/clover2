import { useCallback, useEffect, useMemo, useState } from 'react';
import type { FormEvent } from 'react';
import { useTranslation } from 'react-i18next';
import { AlertCircle, CheckCircle2, LoaderCircle, Play, Square } from 'lucide-react';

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
import { CalibrationPhase, CalibrationStage } from '@/types/calibration.ts';
import { useRosStore } from '@/store/useRosStore';
import { usePageHeader } from '@/store/usePageHeader';
import type { TranslationKey } from '@/i18n/index.ts';
import { CameraInfoPanel } from './CameraInfoPanel.tsx';
import { calibrationPreviewTopic } from './previewTopic.ts';
import { formatStartTime, loadStartTimes, saveStartTime } from './startTimes.ts';

const POLL_INTERVAL_MS = 1_000;
const AUTOMATIC_IMAGE_TOPIC = 'auto';
const targetConfigLabel = (path: string) => path.replace(/\.json$/, '') || path;
const PROGRESS_FIELDS = [
  ['calibration.progressX', 'progress_x', 'minimum_progress_x'],
  ['calibration.progressY', 'progress_y', 'minimum_progress_y'],
  ['calibration.progressSize', 'progress_size', 'minimum_progress_size'],
  ['calibration.progressTiltX', 'progress_tilt_x', 'minimum_progress_tilt_x'],
  ['calibration.progressTiltY', 'progress_tilt_y', 'minimum_progress_tilt_y'],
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

function ProgressMetric({ label, value, minimum }: { label: string; value: number; minimum?: number }) {
  const { t, i18n } = useTranslation();
  const coverage = Math.max(0, Math.min(1, value));
  const format = new Intl.NumberFormat(i18n.resolvedLanguage, {
    style: 'percent',
    maximumFractionDigits: 0,
    roundingMode: 'floor',
  });
  const current = format.format(coverage);
  const hasMinimum = typeof minimum === 'number' && minimum >= 0 && minimum <= 1;
  const fillColor = hasMinimum && value < minimum ? 'bg-muted-foreground' : 'bg-primary';

  return (
    <div className="space-y-1">
      <div className="flex flex-wrap justify-between gap-x-2 text-xs">
        <span>{label}</span>
        <span className="tabular-nums">{hasMinimum ? t('calibration.coverageMinimum', { current, minimum: format.format(minimum) }) : current}</span>
      </div>
      <div className="h-2 overflow-hidden rounded-full bg-muted">
        <div className={`h-full rounded-full transition-[width,background-color] ${fillColor}`} style={{ width: `${coverage * 100}%` }} />
      </div>
    </div>
  );
}

export function CalibrationPage() {
  const { t, i18n } = useTranslation();
  const topics = useRosStore((s) => s.topics);
  const reloadTopics = useRosStore((s) => s.reloadTopics);
  const [cameraNamespace, setCameraNamespace] = useState('/main_camera/camera');
  const [cameraTopic, setCameraTopic] = useState('/main_camera/camera/camera_info');
  const [method, setMethod] = useState<'pinhole' | 'fisheye'>('pinhole');
  const [targetPath, setTargetPath] = useState('');
  const [targetConfigs, setTargetConfigs] = useState<string[]>([]);
  const [configsLoading, setConfigsLoading] = useState(true);
  const [configsError, setConfigsError] = useState<string | null>(null);
  const [configsRevision, setConfigsRevision] = useState(0);
  const [manualImageTopics, setManualImageTopics] = useState<Record<string, string>>({});
  const [sessions, setSessions] = useState<CalibrationStatus[]>([]);
  const [completedSessions, setCompletedSessions] = useState<CalibrationStatus[]>([]);
  const [selectedId, setSelectedId] = useState<string | null>(null);
  const [sessionNumbers, setSessionNumbers] = useState<Record<string, number>>({});
  const [startTimes, setStartTimes] = useState(loadStartTimes);
  const [selectedStatus, setSelectedStatus] = useState<CalibrationStatus | null>(null);
  const [loading, setLoading] = useState(true);
  const [submitting, setSubmitting] = useState(false);
  const [finishing, setFinishing] = useState(false);
  const [cancellingId, setCancellingId] = useState<string | null>(null);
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
  const hasActiveSessions = sessions.length > 0;

  useEffect(() => { void reloadTopics(); }, [reloadTopics]);
  useEffect(() => {
    let active = true;
    void clover2Api.calibration.configs().then((paths) => {
      if (!active) return;
      setTargetConfigs(paths);
      setTargetPath((path) => paths.includes(path) ? path : '');
    }).catch((error: unknown) => {
      if (active) setConfigsError(error instanceof Error ? error.message : '');
    }).finally(() => {
      if (active) setConfigsLoading(false);
    });
    return () => { active = false; };
  }, [configsRevision]);

  const reloadConfigs = () => {
    setConfigsError(null);
    setConfigsLoading(true);
    setConfigsRevision((revision) => revision + 1);
  };

  useEffect(() => {
    if (!hasActiveSessions) return;
    // The session's debug topic can appear in the ROS graph after startup.
    const timer = window.setInterval(() => void reloadTopics(), POLL_INTERVAL_MS);
    return () => window.clearInterval(timer);
  }, [hasActiveSessions, reloadTopics]);

  const refresh = useCallback(async () => {
    try {
      const listed = await clover2Api.calibration.sessions();
      setSessionNumbers((current) => {
        const next = { ...current };
        let nextNumber = Math.max(0, ...Object.values(next)) + 1;
        for (const session of listed) {
          if (next[session.goal_id] === undefined) next[session.goal_id] = nextNumber++;
        }
        return next;
      });
      const active = listed.filter((session) => session.state === 'active');
      const completed = listed.filter((session) => session.state !== 'active');
      setSessions(active);
      setCompletedSessions(completed);
      const firstActive = active[0];
      if (firstActive) {
        setSelectedId((current) => current ?? firstActive.goal_id);
      }
      setCancellingId((current) =>
        current !== null && active.some((session) => session.goal_id === current) ? current : null,
      );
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
    completedSessions.find((session) => session.goal_id === selectedId) ??
    (selectedStatus?.goal_id === selectedId ? selectedStatus : null);
  const feedback = selected?.feedback;
  const startedAt = selected ? startTimes[selected.goal_id] : undefined;
  const previewKey = selectedId ?? '';
  const manualImageTopic = manualImageTopics[previewKey];
  const imageTopicChoice = imageTopics.find(({ name }) => name === manualImageTopic)?.name ?? AUTOMATIC_IMAGE_TOPIC;
  const automaticImageTopic = selectedId !== null && !selected ? '' : calibrationPreviewTopic(
    imageTopics, selected?.camera_namespace,
    selected?.state === 'active' && feedback?.stage !== CalibrationStage.CALIBRATING ? selected.goal_id : undefined,
  );
  const imageTopic = imageTopicChoice === AUTOMATIC_IMAGE_TOPIC ? automaticImageTopic : imageTopicChoice;
  const isPrecalibration = feedback?.phase === CalibrationPhase.PRECALIBRATION;
  const isCalibration = feedback?.phase === CalibrationPhase.CALIBRATION;
  const minimumSamples = feedback?.minimum_samples;
  const supportedFeedback = (isPrecalibration || isCalibration) &&
    typeof minimumSamples === 'number' && Number.isInteger(minimumSamples) && minimumSamples > 0;
  const isComputing = feedback?.stage === CalibrationStage.CALIBRATING;
  const isWaitingForPattern = feedback?.stage === CalibrationStage.WAITING_FOR_BOARD;
  const canFinish = supportedFeedback && isCalibration && !isComputing && feedback.data_sufficient;
  const canStart = !submitting && !configsLoading && configsError === null && targetConfigs.includes(targetPath);

  const start = async (event: FormEvent<HTMLFormElement>) => {
    event.preventDefault();
    if (!canStart) return;
    setSubmitting(true);
    setOperationError(null);
    setNotice(null);
    try {
      const accepted = await clover2Api.calibration.start({
        camera_namespace: cameraNamespace,
        calibration_method: method,
        target_config_path: targetPath,
      });
      const timestamp = Date.now();
      saveStartTime(accepted.goal_id, timestamp);
      setStartTimes((current) => ({ ...current, [accepted.goal_id]: timestamp }));
      setSelectedId(accepted.goal_id);
      void reloadTopics();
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
      await clover2Api.calibration.finish(selectedId);
      setNotice(null);
      await refresh();
    } catch (requestError) {
      setOperationError(requestError instanceof Error ? requestError.message : t('calibration.requestError'));
    } finally {
      setFinishing(false);
    }
  };

  const cancel = async () => {
    if (selectedId === null) return;
    setCancellingId(selectedId);
    setOperationError(null);
    setNotice(null);
    try {
      const response = await clover2Api.calibration.cancel(selectedId);
      if (!response.accepted) {
        setCancellingId(null);
        setOperationError(response.message || t('calibration.cancelRejected'));
        return;
      }
      await refresh();
    } catch (requestError) {
      setCancellingId(null);
      setOperationError(requestError instanceof Error ? requestError.message : t('calibration.requestError'));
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
                <div className="space-y-2">
                  <Label htmlFor="target-config">{t('calibration.targetConfig')}</Label>
                  <Select
                    value={targetPath}
                    onValueChange={setTargetPath}
                    onOpenChange={(open) => { if (open) reloadConfigs(); }}
                    disabled={submitting}
                  >
                    <SelectTrigger id="target-config" className="w-full">
                      <SelectValue placeholder={t('calibration.selectTargetConfig')}>
                        {targetConfigLabel(targetPath)}
                      </SelectValue>
                    </SelectTrigger>
                    <SelectContent position="popper" align="start">
                      {configsLoading ? (
                        <p role="status" className="p-2 text-sm text-muted-foreground">{t('calibration.loadingTargetConfigs')}</p>
                      ) : configsError !== null ? (
                        <p role="alert" className="p-2 text-sm text-destructive">{configsError || t('calibration.requestError')}</p>
                      ) : targetConfigs.length === 0 ? (
                        <p role="status" className="p-2 text-sm text-muted-foreground">{t('calibration.noTargetConfigs')}</p>
                      ) : targetConfigs.map((path) => (
                        <SelectItem key={path} value={path}>{targetConfigLabel(path)}</SelectItem>
                      ))}
                    </SelectContent>
                  </Select>
                </div>
                <Button type="submit" disabled={!canStart} className="w-full"><Play />{submitting ? t('calibration.starting') : t('calibration.start')}</Button>
              </form>
            </CardContent>
          </Card>
          <Card>
            <CardHeader><CardTitle>{t('calibration.sessions')}</CardTitle></CardHeader>
            <CardContent>
              {sessions.length === 0 ? <EmptyState message={t('calibration.noSessions')} /> : (
                <div className="flex flex-wrap gap-2">
                  {sessions.map((session) => (
                    <button
                      key={session.goal_id}
                      type="button"
                      aria-pressed={session.goal_id === selectedId}
                      title={session.camera_namespace}
                      onClick={() => { setSelectedId(session.goal_id); setSelectedStatus(session); }}
                      className={`flex min-w-0 max-w-full items-center gap-2 rounded-md border px-3 py-2 text-sm hover:bg-muted ${session.goal_id === selectedId ? 'border-primary bg-muted' : 'border-border'}`}
                    >
                      {t('calibration.sessionNumber', { number: sessionNumbers[session.goal_id] ?? '—' })}
                      <span className="truncate font-mono text-xs">{session.camera_namespace}</span>
                    </button>
                  ))}
                </div>
              )}
            </CardContent>
          </Card>
          <Card>
            <CardHeader><CardTitle>{t('calibration.completedSessions')}</CardTitle></CardHeader>
            <CardContent>
              {completedSessions.length === 0 ? <EmptyState message={t('calibration.noCompletedSessions')} /> : (
                <div className="flex flex-wrap gap-2">
                  {completedSessions.map((session) => {
                    const number = t('calibration.sessionNumber', { number: sessionNumbers[session.goal_id] ?? '—' });
                    const status = t(STATE_KEYS[session.state]);
                    return (
                      <button
                        key={session.goal_id}
                        type="button"
                        aria-label={`${number}: ${session.camera_namespace} — ${status}`}
                        aria-pressed={session.goal_id === selectedId}
                        title={`${session.camera_namespace} — ${status}`}
                        onClick={() => { setSelectedId(session.goal_id); setSelectedStatus(session); }}
                        className={`flex min-w-0 max-w-full items-center gap-2 rounded-md border px-3 py-2 text-sm transition-colors ${session.goal_id === selectedId ? 'ring-2 ring-primary ring-offset-2 ring-offset-background' : ''} ${session.state === 'succeeded' ? 'border-green-500/50 bg-green-500/10 text-green-700 hover:bg-green-500/20 dark:text-green-400' : session.state === 'failed' ? 'border-destructive/50 bg-destructive/10 text-destructive hover:bg-destructive/20' : session.state === 'canceled' ? 'border-amber-500/50 bg-amber-500/10 text-amber-800 hover:bg-amber-500/20 dark:text-amber-300' : 'border-border bg-muted/40 text-muted-foreground hover:bg-muted'}`}
                      >
                        {number}
                        <span className="truncate font-mono text-xs">{session.camera_namespace}</span>
                      </button>
                    );
                  })}
                </div>
              )}
            </CardContent>
          </Card>
        </section>

        <section aria-label={t('calibration.resultsColumn')} tabIndex={0} className="min-w-0 space-y-4 xl:min-h-0 xl:overflow-y-auto xl:overscroll-contain xl:pr-2">
          <Card>
            <CardHeader><CardTitle>{t('calibration.imageTopic')}</CardTitle></CardHeader>
            <CardContent className="space-y-3">
              {imageTopics.length > 0 && (
                <Select value={imageTopicChoice} onValueChange={(topic) => setManualImageTopics((current) => ({ ...current, [previewKey]: topic }))}>
                  <SelectTrigger className="w-full" aria-label={t('calibration.imageTopic')}>
                    <SelectValue />
                  </SelectTrigger>
                  <SelectContent>
                    <SelectItem value={AUTOMATIC_IMAGE_TOPIC}>{t('calibration.automaticImageTopic')}</SelectItem>
                    {imageTopics.map((topic) => <SelectItem key={topic.name} value={topic.name}>{topic.name}</SelectItem>)}
                  </SelectContent>
                </Select>
              )}
              {imageTopicChoice === AUTOMATIC_IMAGE_TOPIC && imageTopic && <p className="break-all font-mono text-xs text-muted-foreground">{imageTopic}</p>}
              {imageTopic ? (
                <MseVideoStream key={imageTopic} topicName={imageTopic} qosProfile="sensor_data" fitFrame />
              ) : (
                <EmptyState message={t(selectedId !== null ? 'calibration.waitingForCameraVideo' : 'calibration.noImageTopics')} />
              )}
            </CardContent>
          </Card>

          {selected && <Card>
            <CardHeader><CardTitle className="flex items-center gap-2">{selected.state === 'succeeded' ? <CheckCircle2 className="size-4 text-green-500" /> : selected.state === 'failed' ? <AlertCircle className="size-4 text-destructive" /> : null}{t(STATE_KEYS[selected.state])}</CardTitle></CardHeader>
            <CardContent className="space-y-4">
              <div className="font-mono text-xs break-all">{selected.goal_id}</div>
              <div className="space-y-1 text-xs text-muted-foreground">
                <div>{t('calibration.cameraNamespace')}: {selected.camera_namespace}</div>
                <div>{t('calibration.method')}: {t(selected.calibration_method === 'fisheye' ? 'calibration.fisheye' : 'calibration.pinhole')}</div>
                {typeof startedAt === 'number' && <div>
                  {t('calibration.startedAt')}: <time dateTime={new Date(startedAt).toISOString()}>{formatStartTime(startedAt, i18n.resolvedLanguage)}</time>
                </div>}
              </div>
              {feedback && <>
                {!selected.result && <div className="text-sm font-medium">{t('calibration.phase')}: {t(isPrecalibration ? 'calibration.phasePrecalibration' : isCalibration ? 'calibration.phaseCalibration' : 'calibration.stateUnknown')}</div>}
                {!selected.result && !supportedFeedback && <p role="alert" className="text-sm text-destructive">{t('calibration.unsupportedFeedback')}</p>}
                {!selected.result && <div className="text-sm font-medium">
                  {t(canFinish ? 'calibration.dataSufficient' : STAGE_KEYS[feedback.stage] ?? 'calibration.stateUnknown')}
                </div>}
                <p className="text-sm">{t('calibration.samples')}: {supportedFeedback ? t('calibration.sampleCount', { count: feedback.accepted_samples, minimum: minimumSamples }) : feedback.accepted_samples}</p>
                {supportedFeedback && isPrecalibration && !selected.result && <p className="text-xs text-muted-foreground">
                  {isWaitingForPattern && <>{t('calibration.showPattern')}{' '}</>}
                  {t(feedback.accepted_samples >= minimumSamples ? 'calibration.precalibrationMinimumReached' : 'calibration.precalibrationMinimumHint')}
                </p>}
                {supportedFeedback && isCalibration && <div className="grid gap-3 sm:grid-cols-2">
                  {PROGRESS_FIELDS.map(([label, field, minimumField]) => (
                    <ProgressMetric key={field} label={t(label)} value={feedback[field]} minimum={feedback[minimumField]} />
                  ))}
                </div>}
                {!selected.result && supportedFeedback && isCalibration && !isComputing && !canFinish && <p className="text-sm text-muted-foreground">
                  {t(isWaitingForPattern ? 'calibration.showPattern' : 'calibration.dataInsufficient')}
                </p>}
                {selected.state === 'active' && <div className="flex flex-wrap gap-2">
                  <Button onClick={() => void finish()} disabled={finishing || cancellingId !== null || !canFinish}><Square />{finishing || isComputing ? t('calibration.finishing') : t('calibration.finish')}</Button>
                  <Button variant="outline" onClick={() => void cancel()} disabled={finishing || isComputing || cancellingId !== null} aria-busy={cancellingId === selectedId}>
                    {cancellingId === selectedId ? <LoaderCircle className="animate-spin text-primary" /> : <AlertCircle />}
                    <span className={cancellingId === selectedId ? 'animate-pulse' : undefined}>
                      {cancellingId === selectedId ? t('calibration.cancelling') : t('calibration.cancel')}
                    </span>
                  </Button>
                </div>}
              </>}
              {selected.result && <div className="space-y-3 border-t border-border pt-4">
                <h3 className="font-medium">{t('calibration.result')}</h3>
                <p className="text-sm">{selected.result.success ? t('calibration.success') : t('calibration.failure')}</p>
                {selected.result.message && <div role={selected.result.success ? 'status' : 'alert'} className={`flex items-start gap-2 rounded-panel border p-3 text-sm ${selected.result.success ? 'border-amber-500/40 bg-amber-500/10 text-amber-800 dark:text-amber-300' : 'border-destructive/40 bg-destructive/10 text-destructive'}`}><AlertCircle className="mt-0.5 size-4 shrink-0" /><p>{selected.result.message.includes('set_camera_info service is unavailable') ? t('calibration.applyUnavailable') : selected.result.message}</p></div>}
                <dl className="grid grid-cols-2 gap-2 text-sm"><dt>{t('calibration.rms')}</dt><dd>{selected.result.rms_reprojection_error.toFixed(2)}</dd><dt>{t('calibration.observations')}</dt><dd>{selected.result.used_observations}</dd></dl>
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
