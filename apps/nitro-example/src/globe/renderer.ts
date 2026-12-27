import { SnowGlobe } from 'app-snowglobe';
import { Platform } from 'nitro-ui-core';

/**
 * The 3D globe behind its screen. Null on Android, which has no renderer for
 * it.
 */
export const globe = Platform.OS === 'ios' ? new SnowGlobe() : null;
