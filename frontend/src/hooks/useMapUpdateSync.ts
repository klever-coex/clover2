import { useEffect } from 'react';

import { clover2Api } from '../api/clover2.ts';
import { syncExternalMapUpdate } from '../store/mapMutations.ts';

/** Watches the map_server update topic and resyncs on external map switches. */
export function useMapUpdateSync() {
  useEffect(() => {
    let disposed = false;
    let subscription: { close: () => void } | null = null;

    void clover2Api.topics
      .list()
      .then((topics) => {
        if (disposed) return;
        const updateTopic = topics.find((topic) =>
          topic.name.endsWith('/map_server/map_update'),
        );
        if (updateTopic === undefined) return;
        subscription = clover2Api.topics.subscribe(updateTopic.name, {
          onMessage: () => void syncExternalMapUpdate(),
        });
      })
      .catch(() => {
        // discovery is best-effort; the editor still works without it
      });

    return () => {
      disposed = true;
      subscription?.close();
    };
  }, []);
}
