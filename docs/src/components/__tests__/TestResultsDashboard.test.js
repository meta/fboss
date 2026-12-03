/* (c) Meta Platforms, Inc. and affiliates. Confidential and proprietary. */

const assert = require('node:assert/strict');
const Module = require('node:module');
const path = require('node:path');
const test = require('node:test');
const babel = require('@babel/core');
const React = require('react');
const {renderToStaticMarkup} = require('react-dom/server');

const componentPath = path.resolve(__dirname, '../TestResultsDashboard.js');
const compiled = babel.transformFileSync(componentPath, {
  configFile: false,
  babelrc: false,
  presets: [
    [require.resolve('@babel/preset-env'), {targets: {node: 'current'}}],
    require.resolve('@babel/preset-react'),
  ],
});
const componentModule = new Module(componentPath, module);
componentModule.filename = componentPath;
componentModule.paths = Module._nodeModulePaths(path.dirname(componentPath));
componentModule._compile(compiled.code, componentPath);
const Dashboard = componentModule.exports.default;

function render(props) {
  return renderToStaticMarkup(React.createElement(Dashboard, {summary: [], details: [], ...props}));
}

function section(id, total, overrides = {}) {
  return {
    id,
    title: {oss: 'OSS builds', internal: 'Internal builds'}[id],
    summary: [{name: 'Agent HW Test', total, passed: total, failed: 0, skipped: 0, pct: 100}],
    details: [['Agent HW Test', 'brcm/13.3/13.3/tomahawk5/multi_switch', `${id}/agent.csv`, '2026-12-01T10:00:00Z', '2026-12-01T11:00:00Z']],
    availability: [],
    ...overrides,
  };
}

test('defaults to OSS with independent totals and origin controls', () => {
  const html = render({sections: [section('oss', 7), section('internal', 11)]});
  assert.match(html, /OSS builds/);
  assert.match(html, /Internal builds/);
  assert.doesNotMatch(html, /Legacy/);
  assert.match(html, /aria-pressed="true"/);
  assert.match(html, /7 tests/);
  assert.doesNotMatch(html, /11 tests|18 tests/);
  assert.match(html, /href="\/fboss\/test_results\/oss\/agent.csv"/);
  assert.doesNotMatch(html, /href="\/fboss\/test_results\/internal\//);
});

test('explains binary origin without claiming a fully OSS SDK runtime', () => {
  const html = render({sections: [section('oss', 7)]});
  assert.match(html, /open-source build/);
  assert.match(html, /internal runtime files/);
  assert.match(html, /SDK versions/);
});

test('shows actual snapshot and result dates', () => {
  const html = render({sections: [section('oss', 7)], generatedAt: '2026-12-01T12:00:00Z'});
  assert.match(html, /dateTime="2026-12-01T12:00:00Z"/);
  assert.match(html, /dateTime="2026-12-01T10:00:00Z"/);
  assert.match(html, /dateTime="2026-12-01T11:00:00Z"/);
  assert.match(html, /UTC/);
  assert.doesNotMatch(html, /Refreshed weekly/);
});

test('shows old summary and details props as internal results', () => {
  const old = section('internal', 7);
  const html = render({summary: old.summary, details: [['Agent HW Test', old.details[0][1], 'old.csv']]});
  assert.match(html, /Internal builds/);
  assert.match(html, /not recorded as open-source builds/);
  assert.doesNotMatch(html, /Legacy/);
  assert.match(html, /href="\/fboss\/test_results\/old.csv"/);
});

test('distinguishes no reported results from filtered results', () => {
  const html = render({sections: [section('oss', 0, {
    summary: [], details: [], availability: [
      {name: 'Agent HW Test', lookbackDays: 7, state: 'no_results'},
      {name: 'BSP Tests', lookbackDays: 7, state: 'filtered'},
    ],
  })]});
  assert.match(html, /No results available/);
  assert.match(html, /No reported results/);
  assert.match(html, /Excluded by export filters/);
  assert.match(html, /7 days/);
  assert.match(html, /<table aria-label="Suite coverage and query windows">/);
  assert.equal(html.match(/<th scope="col">/g).length, 3);
  assert.doesNotMatch(html, /HEALTHY|100%/);
});

test('all-skipped test results are not labeled benchmarks or healthy', () => {
  const html = render({sections: [section('oss', 7, {
    summary: [{name: 'Agent HW Test', total: 7, passed: 0, failed: 0, skipped: 7, pct: null}],
  })]});
  assert.match(html, /NOT RUN/);
  assert.doesNotMatch(html, /BENCHMARK|HEALTHY|>100%</);
});

test('failed-only results show a zero pass rate', () => {
  const html = render({sections: [section('oss', 7, {
    summary: [{name: 'Agent HW Test', total: 7, passed: 0, failed: 7, skipped: 0, pct: 0}],
  })]});
  assert.match(html, /0.0%/);
});

test('fan and FSDB integration configs show platform tags', () => {
  const html = render({sections: [section('oss', 1, {
    summary: [{name: 'Fan/FSDB Integration Tests', total: 1, passed: 1, failed: 0, skipped: 0, pct: 100}],
    details: [['Fan/FSDB Integration Tests', 'montblanc', 'oss/fan_fsdb.csv']],
  })]});
  assert.match(html, />Platform<\/span>montblanc/);
});
