import type { ButtonHTMLAttributes, ReactNode } from 'react';

export function Button({
  variant = 'default',
  className = '',
  ...props
}: ButtonHTMLAttributes<HTMLButtonElement> & {
  variant?: 'default' | 'primary' | 'quiet';
}) {
  return <button className={`button button-${variant} ${className}`.trim()} {...props} />;
}

export function StatusMessage({
  children,
  error = false,
  className = '',
  id,
}: {
  children: ReactNode;
  error?: boolean;
  className?: string;
  id?: string;
}) {
  return (
    <p id={id} className={`status-message ${error ? 'is-error' : ''} ${className}`.trim()} role="status">
      {children}
    </p>
  );
}

export function StatusPill({ connected, label }: { connected: boolean; label: string }) {
  return (
    <span className={`status-pill ${connected ? 'is-live' : ''}`}>
      <span className="status-dot" aria-hidden="true" />
      <span>{label}</span>
    </span>
  );
}

export function Field({
  label,
  children,
  hint,
}: {
  label: string;
  children: ReactNode;
  hint?: string;
}) {
  return (
    <label className="field">
      <span>{label}</span>
      {children}
      {hint ? <small>{hint}</small> : null}
    </label>
  );
}
