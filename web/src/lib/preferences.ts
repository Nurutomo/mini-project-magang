import { DEFAULT_BROKER_URL, DEFAULT_TOPIC_PREFIX } from './validation';

const PREFS_KEY = 'solar-node-prefs';
const THEME_KEY = 'solar-node-theme';

export type ThemeName = 'light' | 'dark';

export interface BrokerPrefs {
  broker: string;
  prefix: string;
}

export function loadPreferences(): { prefs: BrokerPrefs; saved: boolean; theme: ThemeName | null } {
  const fallback: BrokerPrefs = { broker: DEFAULT_BROKER_URL, prefix: DEFAULT_TOPIC_PREFIX };
  try {
    const raw = localStorage.getItem(PREFS_KEY);
    let prefs = fallback;
    let saved = false;
    if (raw) {
      saved = true;
      const value = JSON.parse(raw) as Partial<BrokerPrefs>;
      prefs = {
        broker: typeof value.broker === 'string' ? value.broker : fallback.broker,
        prefix: typeof value.prefix === 'string' ? value.prefix : fallback.prefix,
      };
    }
    const theme = localStorage.getItem(THEME_KEY);
    return { prefs, saved, theme: theme === 'light' || theme === 'dark' ? theme : null };
  } catch {
    return { prefs: fallback, saved: false, theme: null };
  }
}

export function savePreferences(prefs: BrokerPrefs): void {
  try {
    localStorage.setItem(PREFS_KEY, JSON.stringify(prefs));
  } catch {
    /* storage can be blocked in private modes */
  }
}

export function saveTheme(theme: ThemeName): void {
  try {
    localStorage.setItem(THEME_KEY, theme);
  } catch {
    /* ignore */
  }
}

export function preferredTheme(): ThemeName {
  if (typeof matchMedia !== 'function') return 'light';
  return matchMedia('(prefers-color-scheme: dark)').matches ? 'dark' : 'light';
}
