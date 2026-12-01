r"""Configure dialog for Weather, opened from LCD Manager's Configure button
(LCDWeather.exe runs this as `LCDWeather.exe --configure`).

Lets you choose the weather source, the places to show (one or several; with several the LCD cycles
through them), how often to cycle, units and the Met Office API key, and saves them to
%APPDATA%\Weather\config.json. The running applet notices the change and reloads.
Places can be searched worldwide with Open-Meteo's free geocoder (its ids are GeoNames ids, which is
what BBC Weather uses too).
"""
import ctypes
import json
import tkinter as tk
import urllib.parse
import urllib.request
from tkinter import messagebox, ttk

from settings import CYCLE_OPTIONS, PROVIDERS, VERSION, load_cfg, save_cfg

GEOCODE = 'https://geocoding-api.open-meteo.com/v1/search'
UA = 'LCDWeather/1.0 (personal LCD applet)'


def search_places(text):
    q = urllib.parse.urlencode({'name': text, 'count': 10, 'language': 'en', 'format': 'json'})
    req = urllib.request.Request(f'{GEOCODE}?{q}', headers={'User-Agent': UA})
    with urllib.request.urlopen(req, timeout=10) as r:
        return json.load(r).get('results') or []


def place_label(r):
    return ', '.join(x for x in (r.get('name'), r.get('admin1'), r.get('country')) if x)


class Dialog:
    def __init__(self):
        self.cfg = load_cfg()
        self.active = list(self.cfg['active_locations'])
        self.found = []
        root = self.root = tk.Tk()
        root.title('Weather - Configure')
        root.resizable(False, False)
        pad = {'padx': 10, 'pady': 4}
        frm = ttk.Frame(root, padding=10)
        frm.grid()

        # --- source
        ttk.Label(frm, text='Weather source').grid(row=0, column=0, sticky='nw', **pad)
        self.provider = tk.StringVar(value=self.cfg['provider'])
        box = ttk.Frame(frm)
        box.grid(row=0, column=1, sticky='w')
        notes = {'bbc': 'BBC Weather - no key needed', 'met': 'Met Office - needs a free DataHub API key',
                 'open': 'Open-Meteo - no key needed (UK Met Office model)'}
        for key, _ in PROVIDERS:
            ttk.Radiobutton(box, text=notes.get(key, key), value=key, variable=self.provider,
                            command=self.update_state).pack(anchor='w')
            if key == 'met':   # API key entry sits directly under the Met Office choice
                kr = ttk.Frame(box)
                kr.pack(anchor='w', padx=(24, 0), pady=(0, 2))
                ttk.Label(kr, text='API key').pack(side='left')
                self.key = tk.StringVar(value=self.cfg.get('met_office_api_key', ''))
                self.key_entry = ttk.Entry(kr, textvariable=self.key, width=44)
                self.key_entry.pack(side='left', padx=(8, 0))

        # --- places shown
        ttk.Label(frm, text='Places to show').grid(row=1, column=0, sticky='nw', **pad)
        pl = ttk.Frame(frm)
        pl.grid(row=1, column=1, sticky='w', **pad)
        self.listbox = tk.Listbox(pl, height=6, width=34, exportselection=False)
        self.listbox.grid(row=0, column=0, rowspan=4)
        ttk.Button(pl, text='Move up', command=lambda: self.move(-1)).grid(row=0, column=1, padx=6, sticky='ew')
        ttk.Button(pl, text='Move down', command=lambda: self.move(1)).grid(row=1, column=1, padx=6, sticky='ew')
        ttk.Button(pl, text='Remove', command=self.remove).grid(row=2, column=1, padx=6, sticky='ew')

        ttk.Label(frm, text='Add saved place').grid(row=2, column=0, sticky='w', **pad)
        row = ttk.Frame(frm)
        row.grid(row=2, column=1, sticky='w', **pad)
        self.saved = tk.StringVar()
        self.saved_combo = ttk.Combobox(row, textvariable=self.saved, state='readonly', width=30)
        self.saved_combo.grid(row=0, column=0)
        ttk.Button(row, text='Add', command=self.add_saved).grid(row=0, column=1, padx=(6, 0))

        # --- search
        ttk.Label(frm, text='Find a new place').grid(row=3, column=0, sticky='w', **pad)
        row = ttk.Frame(frm)
        row.grid(row=3, column=1, sticky='w', **pad)
        self.query = tk.StringVar()
        entry = ttk.Entry(row, textvariable=self.query, width=28)
        entry.grid(row=0, column=0)
        entry.bind('<Return>', lambda e: self.search())
        ttk.Button(row, text='Search', command=self.search).grid(row=0, column=1, padx=(6, 0))
        self.results = tk.Listbox(frm, height=4, width=52, exportselection=False)
        self.results.grid(row=4, column=1, sticky='w', **pad)
        self.results.bind('<Double-Button-1>', lambda e: self.add_found())
        ttk.Button(frm, text='Add selected result', command=self.add_found).grid(row=5, column=1, sticky='w', **pad)

        # --- cycling
        ttk.Label(frm, text='Cycle every').grid(row=6, column=0, sticky='w', **pad)
        self.cycle = tk.StringVar(value=dict(CYCLE_OPTIONS).get(self.cfg['cycle_secs'], '10s'))
        self.cycle_combo = ttk.Combobox(frm, textvariable=self.cycle, state='readonly', width=8,
                                        values=[label for _, label in CYCLE_OPTIONS])
        self.cycle_combo.grid(row=6, column=1, sticky='w', **pad)

        ttk.Label(frm, text='Units').grid(row=7, column=0, sticky='w', **pad)
        self.units = tk.StringVar(value=self.cfg['units'])
        ub = ttk.Frame(frm)
        ub.grid(row=7, column=1, sticky='w')
        ttk.Radiobutton(ub, text='Celsius', value='C', variable=self.units).pack(side='left')
        ttk.Radiobutton(ub, text='Fahrenheit', value='F', variable=self.units).pack(side='left', padx=12)

        ttk.Label(frm, text=f'Version {VERSION}', foreground='gray').grid(row=8, column=0, sticky='sw', padx=10, pady=(12, 0))
        bb = ttk.Frame(frm)
        bb.grid(row=8, column=1, sticky='e', pady=(12, 0))
        ttk.Button(bb, text='Save', command=self.save).pack(side='left', padx=6)
        ttk.Button(bb, text='Cancel', command=root.destroy).pack(side='left')

        self.refresh()
        root.bind('<Escape>', lambda e: root.destroy())
        root.update_idletasks()
        root.attributes('-topmost', True)
        root.after(300, lambda: root.attributes('-topmost', False))
        entry.focus_set()

    # ---- state
    def update_state(self):
        self.key_entry.configure(state='normal' if self.provider.get() == 'met' else 'disabled')

    def refresh(self, select=None):
        self.listbox.delete(0, 'end')
        for n in self.active:
            self.listbox.insert('end', n)
        if self.active:
            self.listbox.selection_set(self.active.index(select) if select in self.active else 0)
        spare = [loc['name'] for loc in self.cfg['locations'] if loc['name'] not in self.active]
        self.saved_combo['values'] = spare
        self.saved.set(spare[0] if spare else '')
        self.cycle_combo.configure(state='readonly' if len(self.active) > 1 else 'disabled')
        self.update_state()

    def move(self, delta):
        sel = self.listbox.curselection()
        if not sel:
            return
        i, j = sel[0], sel[0] + delta
        if 0 <= j < len(self.active):
            self.active[i], self.active[j] = self.active[j], self.active[i]
            self.refresh(self.active[j])

    def remove(self):
        sel = self.listbox.curselection()
        if not sel:
            return
        if len(self.active) == 1:
            messagebox.showinfo('Weather', 'At least one place is needed.')
            return
        del self.active[sel[0]]
        self.refresh()

    def add_saved(self):
        name = self.saved.get()
        if name and name not in self.active:
            self.active.append(name)
            self.refresh(name)

    def search(self):
        text = self.query.get().strip()
        if not text:
            return
        try:
            self.found = search_places(text)
        except Exception as e:
            messagebox.showerror('Weather', f'Place search failed:\n{e}')
            return
        self.results.delete(0, 'end')
        for r in self.found:
            self.results.insert('end', place_label(r))
        if not self.found:
            self.results.insert('end', '(no places found)')
        else:
            self.results.selection_set(0)

    def add_found(self):
        sel = self.results.curselection()
        if not sel or not self.found:
            return
        r = self.found[sel[0]]
        name = r['name']
        # same GeoNames id already saved: reuse it, otherwise disambiguate a clashing name
        same = next((loc for loc in self.cfg['locations'] if loc['geonames'] == r['id']), None)
        if same:
            name = same['name']
        else:
            if any(loc['name'] == name for loc in self.cfg['locations']):
                name = f"{r['name']} ({r.get('admin1') or r.get('country_code', '')})"
            self.cfg['locations'].append({'name': name, 'geonames': r['id'], 'lat': r['latitude'],
                                          'lon': r['longitude']})
        if name not in self.active:
            self.active.append(name)
        self.refresh(name)

    def save(self):
        if self.provider.get() == 'met' and not self.key.get().strip():
            if not messagebox.askyesno('Weather', 'Met Office needs an API key and none is entered.\nSave anyway?'):
                return
        secs = next(v for v, label in CYCLE_OPTIONS if label == self.cycle.get())
        cur = self.cfg['location'] if self.cfg['location'] in self.active else self.active[0]
        self.cfg.update(provider=self.provider.get(), active_locations=self.active, location=cur,
                        cycle_secs=secs, units=self.units.get(), met_office_api_key=self.key.get().strip())
        save_cfg(self.cfg)
        self.root.destroy()


def main():
    ctypes.windll.kernel32.CreateMutexW(None, False, 'Weather_ConfigDialog')
    if ctypes.windll.kernel32.GetLastError() == 183:  # already open
        return
    Dialog().root.mainloop()
