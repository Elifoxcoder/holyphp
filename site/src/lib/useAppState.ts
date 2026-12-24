import { useEffect, useSyncExternalStore } from 'react';
import { appStore } from './appStore';

export function useAppState() {
  useEffect(() => {
    appStore.init();
  }, []);
  return useSyncExternalStore(appStore.subscribe, appStore.getSnapshot, appStore.getSnapshot);
}
