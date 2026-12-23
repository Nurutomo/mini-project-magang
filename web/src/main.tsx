import { createRoot } from 'react-dom/client';
import '@fontsource-variable/bricolage-grotesque';
import '@fontsource-variable/manrope';
import '@fontsource/dm-mono/400.css';
import '@fontsource/dm-mono/500.css';
import '@xterm/xterm/css/xterm.css';
import './styles/global.css';
import './styles/app.css';
import App from './App';

createRoot(document.getElementById('root')!).render(<App />);
