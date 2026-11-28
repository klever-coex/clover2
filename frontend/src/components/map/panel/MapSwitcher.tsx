import { Check, ChevronsUpDown, Map as MapIcon } from 'lucide-react';
import { useState } from 'react';
import { useTranslation } from 'react-i18next';

import { clover2Api } from '../../../api/clover2.ts';
import { switchMap } from '../../../store/mapMutations.ts';
import { useMapStore } from '@/store/useMapStore';
import type { MapList } from '@/types/map';
import { Button } from '@/components/ui/button';
import {
  DropdownMenu,
  DropdownMenuContent,
  DropdownMenuItem,
  DropdownMenuLabel,
  DropdownMenuSeparator,
  DropdownMenuTrigger,
} from '@/components/ui/dropdown-menu.tsx';

export function MapSwitcher() {
  const { t } = useTranslation();
  const activeFile = useMapStore((s) => s.mapMeta?.file ?? '');
  const switching = useMapStore((s) => s.switching);
  const saving = useMapStore((s) => s.saving);
  const [list, setList] = useState<MapList | null>(null);
  const [loadError, setLoadError] = useState(false);

  const handleOpenChange = (open: boolean) => {
    if (!open) return;
    setLoadError(false);
    clover2Api.map
      .list()
      .then(setList)
      .catch(() => setLoadError(true));
  };

  const currentFile = list !== null && list.active_file !== '' ? list.active_file : activeFile;

  return (
    <DropdownMenu onOpenChange={handleOpenChange}>
      <DropdownMenuTrigger asChild>
        <Button variant="outline" size="sm" disabled={switching || saving}>
          <MapIcon />
          {switching ? t('map.switching') : t('map.switchMap')}
          <ChevronsUpDown />
        </Button>
      </DropdownMenuTrigger>
      <DropdownMenuContent align="end" className="max-w-72">
        <DropdownMenuLabel>{t('map.switchMap')}</DropdownMenuLabel>
        <DropdownMenuSeparator />
        {list === null && !loadError && (
          <DropdownMenuItem disabled>{t('common.loading')}</DropdownMenuItem>
        )}
        {loadError && <DropdownMenuItem disabled>{t('map.listError')}</DropdownMenuItem>}
        {list !== null && list.maps.length === 0 && (
          <DropdownMenuItem disabled>{t('map.noMaps')}</DropdownMenuItem>
        )}
        {list?.maps.map((entry) => (
          <DropdownMenuItem
            key={entry.file}
            disabled={!entry.valid || entry.file === currentFile}
            title={entry.valid ? entry.file : entry.error}
            onSelect={() => void switchMap(entry.file)}
          >
            <Check className={entry.file === currentFile ? '' : 'invisible'} />
            <span className="truncate font-mono text-xs">{entry.file}</span>
          </DropdownMenuItem>
        ))}
      </DropdownMenuContent>
    </DropdownMenu>
  );
}
