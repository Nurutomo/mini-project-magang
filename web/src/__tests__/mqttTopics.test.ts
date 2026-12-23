import { describe, expect, it } from 'vitest';
import { subscriptionChange } from '../lib/mqttTopics';

describe('MQTT topic subscription changes', () => {
  it('subscribes to the initial prefix without an unsubscribe', () => {
    expect(subscriptionChange('', 'lab/sensor')).toEqual({
      prefix: 'lab/sensor',
      subscribe: 'lab/sensor/+/state',
      unsubscribe: null,
    });
  });

  it('replaces the prior prefix filter when the prefix changes', () => {
    expect(subscriptionChange('lab/old', '/lab/new/')).toEqual({
      prefix: 'lab/new',
      subscribe: 'lab/new/+/state',
      unsubscribe: 'lab/old/+/state',
    });
  });

  it('does nothing when normalization leaves the active prefix unchanged', () => {
    expect(subscriptionChange('lab/sensor/', '/lab/sensor')).toBeNull();
  });
});
