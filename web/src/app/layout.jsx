import './globals.css';

export const metadata = {
  title: 'SearchX — Independent Search Technology',
  description:
    'A thoughtfully engineered search experience built from the ground up with C++20 BM25F, PageRank, PostgreSQL, and Redis.',
};

// No-flash theme initializer reading localStorage('searchx-settings') before first paint.
const THEME_SCRIPT = `
(function() {
  try {
    var raw = localStorage.getItem('searchx-settings');
    var theme = raw ? (JSON.parse(raw).theme || 'light') : 'light';
    var prefersDark = window.matchMedia('(prefers-color-scheme: dark)').matches;
    if (theme === 'dark' || (theme === 'system' && prefersDark)) {
      document.documentElement.classList.add('dark');
    } else {
      document.documentElement.classList.remove('dark');
    }
  } catch (e) {}
})();
`;

export default function RootLayout({ children }) {
  return (
    <html lang="en" suppressHydrationWarning>
      <head>
        <link rel="preconnect" href="https://fonts.googleapis.com" />
        <link rel="preconnect" href="https://fonts.gstatic.com" crossOrigin="anonymous" />
        <link
          href="https://fonts.googleapis.com/css2?family=IBM+Plex+Mono:wght@400;500&family=Inter:wght@400;500;600&family=Lora:ital,wght@0,400;0,500;0,600;1,400&display=swap"
          rel="stylesheet"
        />
        <script dangerouslySetInnerHTML={{ __html: THEME_SCRIPT }} />
      </head>
      <body className="min-h-screen flex flex-col bg-paper font-sans text-ink">
        {children}
      </body>
    </html>
  );
}
