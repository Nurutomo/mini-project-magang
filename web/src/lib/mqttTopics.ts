import { cleanTopicPrefix } from './validation';

export interface SubscriptionChange {
  subscribe: string;
  unsubscribe: string | null;
  prefix: string;
}

export function subscriptionChange(
  previousPrefix: string,
  nextPrefix: string,
): SubscriptionChange | null {
  const prefix = cleanTopicPrefix(nextPrefix);
  const previous = previousPrefix ? cleanTopicPrefix(previousPrefix) : '';
  if (previous === prefix) return null;
  return {
    subscribe: `${prefix}/+/state`,
    unsubscribe: previous ? `${previous}/+/state` : null,
    prefix,
  };
}
