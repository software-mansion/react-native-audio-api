import type { FC } from 'react';
import type { AnalyserNode } from 'nitro-audio-api';

import Canvas from './Canvas';
import Charts from './Charts';

interface FreqTimeChartProps {
  analyser: AnalyserNode;
  isAnimating: boolean;
}

const FreqTimeChart: FC<FreqTimeChartProps> = ({ analyser, isAnimating }) => (
  <Canvas isAnimating={isAnimating}>
    <Charts.TimeChart analyser={analyser} />
    <Charts.FrequencyChart analyser={analyser} />
  </Canvas>
);

export default FreqTimeChart;
