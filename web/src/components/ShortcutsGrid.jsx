'use client';

import { useEffect, useState } from 'react';
import { Pencil, Plus, RotateCcw, Trash2, X } from 'lucide-react';
import {
  DEFAULT_SHORTCUTS,
  getFaviconUrl,
  loadShortcuts,
  normalizeShortcutUrl,
  saveShortcuts,
} from '@/lib/preferences';

function ShortcutIcon({ name, url }) {
  const [failed, setFailed] = useState(false);
  const favicon = getFaviconUrl(url);
  const initial = (name || '?').trim().charAt(0).toUpperCase();

  useEffect(() => {
    setFailed(false);
  }, [url]);

  if (!favicon || failed) {
    return (
      <span className="flex h-8 w-8 items-center justify-center rounded-[3px] border border-rule bg-paper font-serif text-sm font-medium text-ink">
        {initial}
      </span>
    );
  }

  return (
    <span className="flex h-8 w-8 items-center justify-center rounded-[3px] border border-rule bg-paper">
      <img
        src={favicon}
        alt=""
        width={18}
        height={18}
        loading="lazy"
        onError={() => setFailed(true)}
        className="h-[18px] w-[18px] object-contain"
      />
    </span>
  );
}

export default function ShortcutsGrid() {
  const [shortcuts, setShortcuts] = useState([]);
  const [hydrated, setHydrated] = useState(false);
  const [modalOpen, setModalOpen] = useState(false);
  const [editingId, setEditingId] = useState(null);
  const [nameInput, setNameInput] = useState('');
  const [urlInput, setUrlInput] = useState('');
  const [formError, setFormError] = useState('');

  useEffect(() => {
    setShortcuts(loadShortcuts());
    setHydrated(true);
  }, []);

  const persist = (next) => {
    setShortcuts(next);
    saveShortcuts(next);
  };

  const openAdd = () => {
    setEditingId(null);
    setNameInput('');
    setUrlInput('');
    setFormError('');
    setModalOpen(true);
  };

  const openEdit = (item) => {
    setEditingId(item.id);
    setNameInput(item.name);
    setUrlInput(item.url);
    setFormError('');
    setModalOpen(true);
  };

  const handleSave = (e) => {
    e.preventDefault();
    const name = nameInput.trim();
    const url = normalizeShortcutUrl(urlInput);
    if (!name) {
      setFormError('Enter a short website name.');
      return;
    }
    if (!url) {
      setFormError('Enter a valid http:// or https:// URL.');
      return;
    }

    if (editingId) {
      persist(shortcuts.map((s) => (s.id === editingId ? { ...s, name, url } : s)));
    } else {
      const id = `sc-${Date.now()}-${Math.random().toString(36).slice(2, 6)}`;
      persist([...shortcuts, { id, name, url }]);
    }
    setModalOpen(false);
  };

  const handleDelete = (id) => {
    persist(shortcuts.filter((s) => s.id !== id));
  };

  const handleReset = () => {
    persist(DEFAULT_SHORTCUTS);
  };

  if (!hydrated) return null;

  return (
    <section aria-label="Website shortcuts" className="w-full">
      <div className="mb-3 flex items-center justify-between">
        <h2 className="font-mono text-[10.5px] uppercase tracking-[0.14em] text-muted">
          Shortcuts
        </h2>
        <div className="flex items-center gap-3 text-[11px]">
          <button
            type="button"
            onClick={openAdd}
            className="inline-flex items-center gap-1 text-muted transition-colors hover:text-ink"
          >
            <Plus className="h-3.5 w-3.5" />
            Add
          </button>
          {shortcuts.length === 0 && (
            <button
              type="button"
              onClick={handleReset}
              className="inline-flex items-center gap-1 text-muted transition-colors hover:text-accent"
            >
              <RotateCcw className="h-3 w-3" />
              Restore defaults
            </button>
          )}
        </div>
      </div>

      <div className="grid grid-cols-2 gap-2.5 sm:grid-cols-3 md:grid-cols-5 lg:grid-cols-6">
        {shortcuts.map((item) => (
          <div
            key={item.id}
            className="group relative flex flex-col items-center rounded-[3px] border border-rule bg-surface p-3.5 text-center transition-colors hover:border-[var(--rule-strong)]"
          >
            <div className="absolute right-1.5 top-1.5 flex items-center gap-0.5 opacity-0 transition-opacity focus-within:opacity-100 group-hover:opacity-100">
              <button
                type="button"
                onClick={() => openEdit(item)}
                aria-label={`Edit ${item.name}`}
                className="rounded-[2px] p-1 text-muted hover:bg-paper hover:text-ink"
              >
                <Pencil className="h-3 w-3" />
              </button>
              <button
                type="button"
                onClick={() => handleDelete(item.id)}
                aria-label={`Delete ${item.name}`}
                className="rounded-[2px] p-1 text-muted hover:bg-paper hover:text-accent"
              >
                <Trash2 className="h-3 w-3" />
              </button>
            </div>

            <a
              href={item.url}
              target="_blank"
              rel="noopener noreferrer"
              className="flex w-full flex-col items-center gap-2 focus:outline-none"
            >
              <ShortcutIcon name={item.name} url={item.url} />
              <span className="w-full truncate text-xs font-medium text-ink">{item.name}</span>
            </a>
          </div>
        ))}

        <button
          type="button"
          onClick={openAdd}
          className="flex min-h-[86px] flex-col items-center justify-center gap-2 rounded-[3px] border border-dashed border-rule bg-transparent p-3.5 text-muted transition-colors hover:border-ink hover:text-ink"
        >
          <span className="flex h-8 w-8 items-center justify-center rounded-[3px] border border-rule">
            <Plus className="h-4 w-4" />
          </span>
          <span className="text-xs">Add site</span>
        </button>
      </div>

      {/* Minimal Add / Edit Shortcut Modal */}
      {modalOpen && (
        <div
          role="dialog"
          aria-modal="true"
          aria-label={editingId ? 'Edit shortcut' : 'Add shortcut'}
          className="fixed inset-0 z-50 flex items-center justify-center bg-black/35 px-4"
        >
          <form
            onSubmit={handleSave}
            className="w-full max-w-sm rounded-[3px] border border-rule bg-surface p-5"
          >
            <div className="mb-4 flex items-center justify-between">
              <h3 className="font-serif text-lg text-ink">
                {editingId ? 'Edit shortcut' : 'Add website'}
              </h3>
              <button
                type="button"
                onClick={() => setModalOpen(false)}
                aria-label="Close modal"
                className="p-1 text-muted hover:text-ink"
              >
                <X className="h-4 w-4" />
              </button>
            </div>

            {formError && (
              <p className="mb-3 border-l-2 border-accent pl-2.5 text-xs text-accent">
                {formError}
              </p>
            )}

            <div className="space-y-3">
              <div>
                <label className="mb-1 block font-mono text-[10.5px] uppercase tracking-wider text-muted">
                  Name
                </label>
                <input
                  type="text"
                  autoFocus
                  maxLength={32}
                  value={nameInput}
                  onChange={(e) => setNameInput(e.target.value)}
                  placeholder="e.g. Wikipedia"
                  className="w-full rounded-[3px] border border-rule bg-paper/50 px-3 py-2 text-sm text-ink outline-none focus:border-ink focus:bg-surface"
                />
              </div>
              <div>
                <label className="mb-1 block font-mono text-[10.5px] uppercase tracking-wider text-muted">
                  URL
                </label>
                <input
                  type="text"
                  value={urlInput}
                  onChange={(e) => setUrlInput(e.target.value)}
                  placeholder="https://en.wikipedia.org"
                  className="w-full rounded-[3px] border border-rule bg-paper/50 px-3 py-2 font-mono text-xs text-ink outline-none focus:border-ink focus:bg-surface"
                />
              </div>
            </div>

            <div className="mt-5 flex items-center justify-end gap-2">
              <button
                type="button"
                onClick={() => setModalOpen(false)}
                className="rounded-[3px] border border-rule px-3.5 py-1.5 text-xs font-medium text-muted hover:text-ink"
              >
                Cancel
              </button>
              <button
                type="submit"
                className="rounded-[3px] bg-ink px-4 py-1.5 text-xs font-medium text-paper transition-opacity hover:opacity-90"
              >
                {editingId ? 'Save changes' : 'Add shortcut'}
              </button>
            </div>
          </form>
        </div>
      )}
    </section>
  );
}
