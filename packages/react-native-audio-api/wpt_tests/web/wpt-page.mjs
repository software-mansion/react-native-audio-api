// Runs in every WPT page before the test: puts the web build in the place of the browser's classes,
// with the same allowances for its errors as on native.
import * as api from './api.mjs';

import { wrapAudioNodeConstructors } from '../wpt/wrap-audio-node-constructors.mjs';
import {
  setCurrentTestWindow,
  wrapWebAudioRealmErrors,
} from '../wpt/wpt-utils.mjs';

setCurrentTestWindow(window);
Object.assign(window, api);
wrapAudioNodeConstructors(window);
wrapWebAudioRealmErrors(window);

const response = await fetch(`${window.location.pathname}?source`);
document.open();
document.write(await response.text());
document.close();
