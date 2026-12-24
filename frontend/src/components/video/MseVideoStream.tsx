import { useRef, useState } from 'react';
import type { SyntheticEvent } from 'react';
import { useTranslation } from 'react-i18next';

import { useMseStream } from '@/hooks/useMseStream';
import type { VideoQosProfile } from '@/utils/videoStream';
import { ErrorState } from '../common/ErrorState.tsx';
import { Spinner } from '@/components/ui/spinner';

interface MseVideoStreamProps {
  topicName: string;
  qosProfile?: VideoQosProfile;
  fitFrame?: boolean;
}

export function MseVideoStream({ topicName, qosProfile, fitFrame = false }: MseVideoStreamProps) {
  const { t } = useTranslation();
  const videoRef = useRef<HTMLVideoElement>(null);
  const { status, retry } = useMseStream(topicName, videoRef, qosProfile);
  const [aspectRatio, setAspectRatio] = useState(4 / 3);

  const updateAspectRatio = ({ currentTarget }: SyntheticEvent<HTMLVideoElement>) => {
    const { videoWidth, videoHeight } = currentTarget;
    if (videoWidth > 0 && videoHeight > 0) setAspectRatio(videoWidth / videoHeight);
  };

  return (
    <div
      className={fitFrame ? 'relative mx-auto overflow-hidden rounded-panel border border-border bg-background' : 'relative size-full bg-background'}
      style={fitFrame ? { aspectRatio, width: `min(100%, ${52 * aspectRatio}dvh)` } : undefined}
    >
      {status === 'error' ? (
        <div className="absolute inset-0 flex items-center justify-center overflow-auto p-2 sm:p-6">
          <ErrorState message={t('video.streamError')} onRetry={retry} />
        </div>
      ) : (
        <>
          <video
            ref={videoRef}
            autoPlay
            muted
            playsInline
            onLoadedMetadata={fitFrame ? updateAspectRatio : undefined}
            onResize={fitFrame ? updateAspectRatio : undefined}
            className="absolute inset-0 size-full object-contain"
          />
          {status === 'loading' && (
            <div className="absolute inset-0 flex items-center justify-center bg-background/60">
              <Spinner className="size-8 text-primary" />
            </div>
          )}
        </>
      )}
    </div>
  );
}
