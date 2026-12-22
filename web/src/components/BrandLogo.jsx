import Link from 'next/link';

/**
 * Editorial SearchX emblem: ruled archival registration frame containing
 * intersecting strokes and a single terracotta registration dot.
 * Uses `currentColor` so it adapts cleanly to both warm light and warm dark themes.
 */
export function SearchXMark({ className = 'h-6 w-6' }) {
  return (
    <svg
      xmlns="http://www.w3.org/2000/svg"
      viewBox="0 0 64 64"
      fill="none"
      aria-hidden="true"
      className={className}
    >
      <rect x="6" y="6" width="52" height="52" rx="4" stroke="currentColor" strokeWidth="2.6" />
      <path
        d="M18 18L46 46M46 18L18 46"
        stroke="currentColor"
        strokeWidth="3.4"
        strokeLinecap="butt"
      />
      <circle cx="32" cy="32" r="4.6" fill="var(--accent)" />
    </svg>
  );
}

export default function BrandLogo({ size = 'md', href = '/' }) {
  const sizes = {
    sm: { icon: 'h-5 w-5', text: 'text-[18px]', gap: 'gap-2' },
    md: { icon: 'h-6 w-6', text: 'text-[20px]', gap: 'gap-2.5' },
    lg: { icon: 'h-10 w-10 sm:h-11 sm:w-11', text: 'text-[36px] sm:text-[42px]', gap: 'gap-3' },
  };
  const s = sizes[size] || sizes.md;

  const content = (
    <span className={`inline-flex items-center ${s.gap} select-none text-ink`}>
      <SearchXMark className={`${s.icon} shrink-0`} />
      <span className={`${s.text} font-serif font-semibold tracking-[-0.02em] leading-none`}>
        Search<span className="text-accent">X</span>
      </span>
    </span>
  );

  if (!href) return content;
  return (
    <Link
      href={href}
      aria-label="SearchX home"
      className="inline-flex items-center focus:outline-none focus-visible:underline"
    >
      {content}
    </Link>
  );
}
