import { useEffect, useRef } from 'react';
import {
  CategoryScale,
  Chart,
  Filler,
  LineController,
  LineElement,
  LinearScale,
  PointElement,
  Tooltip,
  type ChartConfiguration,
} from 'chart.js';
import { formatNumber } from '../lib/format';

Chart.register(CategoryScale, LinearScale, LineController, LineElement, PointElement, Filler, Tooltip);

export interface SparkPoint {
  time: number;
  value: number;
}

interface SparklineProps {
  points: SparkPoint[];
  label: string;
  unit: string;
  decimals: number;
  tone?: 'accent' | 'solar';
}

function token(name: string, fallback: string): string {
  if (typeof window === 'undefined') return fallback;
  return getComputedStyle(document.documentElement).getPropertyValue(name).trim() || fallback;
}

function withAlpha(color: string, alpha: number): string {
  const hex = color.match(/^#([0-9a-f]{3}|[0-9a-f]{6})$/i)?.[1];
  if (!hex) return color;
  const full = hex.length === 3 ? hex.split('').map((part) => part + part).join('') : hex;
  const value = Number.parseInt(full, 16);
  return `rgba(${(value >> 16) & 255}, ${(value >> 8) & 255}, ${value & 255}, ${alpha})`;
}

function readColors(tone: SparklineProps['tone']) {
  return {
    line: token(tone === 'solar' ? '--solar' : '--accent', '#08765b'),
    surface: token('--surface-solid', '#ffffff'),
    ink: token('--ink', '#10241d'),
    muted: token('--muted', '#5d7468'),
    border: token('--line-strong', 'rgba(20, 57, 43, 0.24)'),
    font: token('--font-mono', 'ui-monospace, monospace'),
  };
}

export function Sparkline({ points, label, unit, decimals, tone = 'accent' }: SparklineProps) {
  const canvasRef = useRef<HTMLCanvasElement>(null);
  const chartRef = useRef<Chart<'line'> | null>(null);
  const pointsRef = useRef(points);
  pointsRef.current = points;

  useEffect(() => {
    const canvas = canvasRef.current;
    if (!canvas) return;
    let colors = readColors(tone);

    const config: ChartConfiguration<'line'> = {
      type: 'line',
      data: {
        labels: [],
        datasets: [
          {
            data: [],
            borderColor: colors.line,
            borderWidth: 2,
            fill: true,
            tension: 0.28,
            pointRadius: 0,
            pointHoverRadius: 3,
            pointHoverBorderWidth: 2,
            pointHoverBackgroundColor: colors.line,
            pointHoverBorderColor: colors.surface,
            pointHitRadius: 14,
            backgroundColor: (context) => {
              const { chart } = context;
              const { ctx, chartArea } = chart;
              if (!chartArea) return withAlpha(colors.line, 0.16);
              const gradient = ctx.createLinearGradient(0, chartArea.top, 0, chartArea.bottom);
              gradient.addColorStop(0, withAlpha(colors.line, 0.3));
              gradient.addColorStop(1, withAlpha(colors.line, 0));
              return gradient;
            },
          },
        ],
      },
      options: {
        responsive: true,
        maintainAspectRatio: false,
        animation: false,
        interaction: { mode: 'index', intersect: false },
        layout: { padding: { top: 5, right: 3, bottom: 2, left: 3 } },
        plugins: {
          legend: { display: false },
          tooltip: {
            displayColors: false,
            backgroundColor: colors.surface,
            titleColor: colors.muted,
            bodyColor: colors.ink,
            borderColor: colors.border,
            borderWidth: 1,
            cornerRadius: 8,
            padding: 8,
            titleFont: { family: colors.font, size: 10, weight: 400 },
            bodyFont: { family: colors.font, size: 11, weight: 500 },
            callbacks: {
              title: (items) => {
                const point = pointsRef.current[items[0]?.dataIndex ?? -1];
                return point ? new Date(point.time).toLocaleTimeString('id-ID') : '';
              },
              label: (item) => `${formatNumber(item.parsed.y, decimals)} ${unit}`,
            },
          },
        },
        scales: {
          x: { display: false, grid: { display: false }, border: { display: false } },
          y: { display: false, grace: '12%', grid: { display: false }, border: { display: false } },
        },
      },
    };

    const chart = new Chart(canvas, config);
    chartRef.current = chart;

    const updateColors = () => {
      colors = readColors(tone);
      const dataset = chart.data.datasets[0];
      dataset.borderColor = colors.line;
      dataset.pointHoverBackgroundColor = colors.line;
      dataset.pointHoverBorderColor = colors.surface;
      const tooltip = chart.options.plugins?.tooltip;
      if (tooltip) {
        tooltip.backgroundColor = colors.surface;
        tooltip.titleColor = colors.muted;
        tooltip.bodyColor = colors.ink;
        tooltip.borderColor = colors.border;
        if (tooltip.titleFont && typeof tooltip.titleFont !== 'function') {
          tooltip.titleFont = { ...tooltip.titleFont, family: colors.font };
        }
        if (tooltip.bodyFont && typeof tooltip.bodyFont !== 'function') {
          tooltip.bodyFont = { ...tooltip.bodyFont, family: colors.font };
        }
      }
      chart.update('none');
    };

    const observer = new MutationObserver(updateColors);
    observer.observe(document.documentElement, { attributes: true, attributeFilter: ['data-theme'] });
    const media = window.matchMedia('(prefers-color-scheme: dark)');
    media.addEventListener('change', updateColors);

    return () => {
      observer.disconnect();
      media.removeEventListener('change', updateColors);
      chart.destroy();
      chartRef.current = null;
    };
  }, [decimals, tone, unit]);

  useEffect(() => {
    const chart = chartRef.current;
    if (!chart) return;
    chart.data.labels = points.map((point) => String(point.time));
    chart.data.datasets[0].data = points.map((point) => point.value);
    chart.update('none');
  }, [points]);

  return (
    <div className="sparkline">
      <canvas
        ref={canvasRef}
        role="img"
        aria-label={`${label}, ${points.length} sampel terakhir`}
      />
      {points.length < 2 ? <span className="sparkline-empty-label">Menunggu data</span> : null}
    </div>
  );
}
