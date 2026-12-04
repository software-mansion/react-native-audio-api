export function getAngle(stepIdx: number, maxSteps: number) {
  return (stepIdx / maxSteps) * Math.PI * 2 - Math.PI / 2;
}

export function getPointCX(angle: number, radius: number, outerCX: number) {
  return Math.cos(angle) * radius + outerCX;
}

export function getPointCY(angle: number, radius: number, outerCY: number) {
  return Math.sin(angle) * radius + outerCY;
}
