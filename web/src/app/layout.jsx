import './globals.css';

export const metadata = {
  title: 'SearchX — Independent Search Technology',
  description:
    'A thoughtfully engineered search engine built from the ground up with C++20 BM25, PageRank, PostgreSQL, and Redis.',
};

export default function RootLayout({ children }) {
  return (
    <html lang="en">
      <head>
        <link rel="preconnect" href="https://fonts.googleapis.com" />
        <link rel="preconnect" href="https://fonts.gstatic.com" crossOrigin="anonymous" />
        <link
          href="https://fonts.googleapis.com/css2?family=IBM+Plex+Mono:wght@400;500&family=Inter:wght@400;500;600&family=Lora:ital,wght@0,400;0,500;0,600;1,400&display=swap"
          rel="stylesheet"
        />
      </head>
      <body className="min-h-screen flex flex-col bg-paper font-sans text-ink">
        {children}
      </body>
    </html>
  );
}
