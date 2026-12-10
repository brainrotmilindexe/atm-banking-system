/* ATM SYSTEM — interface layer.
 * This file owns presentation only. Every balance, limit and transfer is
 * validated and calculated by the C engine through /api. */
(() => {
  'use strict';

  const shell = document.getElementById('shell');
  const overlay = document.getElementById('overlay');
  const toastEl = document.getElementById('toast');

  const state = {
    token: localStorage.getItem('atm.token') || '',
    profile: null,
    account: null,
    stats: null,
  };

  const ROUTES = {
    landing: { title: 'ATM SYSTEM', public: true },
    register: { title: 'Open an account', public: true },
    login: { title: 'Sign in', public: true },
    about: { title: 'About the project' },
    dashboard: { title: 'Dashboard' },
    balance: { title: 'Balance enquiry' },
    withdraw: { title: 'Cash withdrawal' },
    deposit: { title: 'Cash deposit' },
    transfer: { title: 'Money transfer' },
    'change-pin': { title: 'Change PIN' },
    history: { title: 'Transaction history' },
    mini: { title: 'Mini statement' },
    settings: { title: 'Account settings' },
  };

  /* ---------------- small helpers ---------------- */

  const esc = (s) => String(s ?? '').replace(/[&<>"']/g, (c) => (
    { '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' }[c]
  ));

  const inr = (s) => String(s ?? 'Rs 0.00').replace(/^Rs /, '₹');

  const last4 = (s) => (s ? '···' + String(s).slice(-4) : '—');

  const today = () => new Date().toLocaleDateString('en-IN', {
    day: '2-digit', month: 'short', year: 'numeric',
  });

  const greeting = () => {
    const h = new Date().getHours();
    if (h < 12) return 'Good morning';
    if (h < 17) return 'Good afternoon';
    return 'Good evening';
  };

  const btnBusy = (btn, busy, label) => {
    if (!btn) return;
    if (busy) {
      btn.dataset.label = btn.textContent;
      btn.textContent = label || 'Working…';
      btn.disabled = true;
    } else {
      btn.textContent = btn.dataset.label || btn.textContent;
      btn.disabled = false;
    }
  };

  let toastTimer = null;
  function toast(message, kind = '') {
    toastEl.textContent = message;
    toastEl.className = 'toast show ' + kind;
    clearTimeout(toastTimer);
    toastTimer = setTimeout(() => { toastEl.className = 'toast ' + kind; }, 4200);
  }

  function showError(el, message) {
    if (!el) { toast(message, 'err'); return; }
    el.textContent = message;
    el.classList.add('show');
    el.scrollIntoView({ behavior: 'smooth', block: 'nearest' });
  }

  function clearError(el) {
    if (!el) return;
    el.classList.remove('show');
    el.textContent = '';
  }

  /* ---------------- engine bridge ---------------- */

  async function api(command, args = []) {
    let res;
    try {
      res = await fetch('/api', {
        method: 'POST',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify({ token: state.token, command, args }),
      });
    } catch (e) {
      return { ok: false, error: 'Cannot reach the banking server. Is it running?' };
    }
    let data;
    try {
      data = await res.json();
    } catch (e) {
      return { ok: false, error: 'The banking server returned an invalid response.' };
    }
    if (!data.ok && /session/i.test(data.error || '')) {
      clearSession();
    }
    return data;
  }

  function setSession(data) {
    if (data.token) {
      state.token = data.token;
      localStorage.setItem('atm.token', data.token);
    }
    if (data.customer) state.profile = data.customer;
    if (data.account) state.account = data.account;
  }

  function clearSession() {
    state.token = '';
    state.profile = null;
    state.account = null;
    state.stats = null;
    localStorage.removeItem('atm.token');
  }

  async function logout() {
    if (state.token) await api('LOGOUT');
    clearSession();
    closeOverlay();
    toast('Session closed.');
    go('#/');
  }

  function go(hash) {
    if (location.hash === hash) render();
    else location.hash = hash;
  }

  /* ---------------- modal ---------------- */

  let lastFocus = null;

  function overlayFocusables() {
    return [...overlay.querySelectorAll('button, [href], input, select, textarea, [tabindex]:not([tabindex="-1"])')]
      .filter((el) => !el.disabled && el.offsetParent !== null);
  }

  function trapOverlayFocus(e) {
    if (e.key !== 'Tab') return;
    const items = overlayFocusables();
    if (!items.length) { e.preventDefault(); return; }
    const first = items[0];
    const last = items[items.length - 1];
    if (e.shiftKey && document.activeElement === first) { e.preventDefault(); last.focus(); }
    else if (!e.shiftKey && document.activeElement === last) { e.preventDefault(); first.focus(); }
  }

  function openOverlay(html, label = 'Transaction receipt') {
    lastFocus = document.activeElement;
    overlay.innerHTML = `<div class="receipt-wrap printable" role="dialog" aria-modal="true" aria-label="${esc(label)}" tabindex="-1">${html}</div>`;
    overlay.classList.add('show');
    overlay.setAttribute('aria-hidden', 'false');
    document.body.style.overflow = 'hidden';
    document.addEventListener('keydown', trapOverlayFocus);
    const first = overlayFocusables()[0];
    (first || overlay.querySelector('[role="dialog"]')).focus();
  }

  function closeOverlay() {
    document.removeEventListener('keydown', trapOverlayFocus);
    overlay.classList.remove('show');
    overlay.setAttribute('aria-hidden', 'true');
    overlay.innerHTML = '';
    document.body.style.overflow = '';
    if (lastFocus && lastFocus.isConnected && lastFocus !== document.body) lastFocus.focus();
    else { const fallback = document.getElementById('view'); if (fallback) fallback.focus(); }
    lastFocus = null;
  }

  overlay.addEventListener('click', (e) => {
    if (e.target === overlay) closeOverlay();
    if (e.target.closest('[data-close]')) closeOverlay();
  });
  document.addEventListener('keydown', (e) => {
    if (e.key === 'Escape' && overlay.classList.contains('show')) closeOverlay();
  });

  /* The skip link must not change the hash: the router treats every hashchange
     as a new page and would replace the focus target. */
  const skipLink = document.querySelector('.skip');
  if (skipLink) {
    skipLink.addEventListener('click', (e) => {
      e.preventDefault();
      const target = document.getElementById('view');
      if (target) { target.focus(); target.scrollIntoView({ block: 'start' }); }
    });
  }

  /* Copy one document into the print-only area, then open the print dialog.
     The area is cleared by the browser's afterprint event. */
  function printDoc(node, kind) {
    const area = document.getElementById('print-area');
    if (!node || !area) { window.print(); return; }
    area.innerHTML = '';
    const clone = node.cloneNode(true);
    clone.classList.remove('printable');
    clone.removeAttribute('id');
    area.appendChild(clone);
    document.body.classList.add('printing');
    document.body.classList.add('printing-' + kind);
    const cleanup = () => {
      document.body.classList.remove('printing', 'printing-receipt', 'printing-statement');
      area.innerHTML = '';
    };
    window.addEventListener('afterprint', cleanup, { once: true });
    setTimeout(() => window.print(), 60);
  }

  function showReceipt(r, options = {}) {
    const t = r.receipt;
    if (!t) { toast('Transaction completed.', 'ok'); return; }
    const isCredit = t.type === 'Cash Deposit' || t.type === 'Transfer In';
    const rows = [
      ['Transaction ID', esc(t.id)],
      ['Reference', esc(t.reference)],
      ['Date and time', esc(t.date)],
      ['Account', esc(t.account)],
      ['Type', esc(t.type)],
    ];
    if (t.related) {
      rows.push(['Related account', esc(last4(t.related)) + (t.related_name ? ' · ' + esc(t.related_name) : '')]);
    }
    rows.push(['Balance after', inr(t.balance)]);
    openOverlay(`
      <div class="receipt">
        <div class="receipt-brand">
          <div><b>ATM SYSTEM</b><span>Simulated banking terminal</span></div>
          <em>${esc(t.status)}<br>${isCredit ? 'CREDIT' : 'DEBIT'}</em>
        </div>
        <div class="receipt-status">${isCredit ? 'Funds credited' : 'Funds debited'} · ${esc(t.status)}</div>
        <div class="receipt-amount">${inr(t.amount)}</div>
        ${rows.map(([k, v]) => `<div class="receipt-row"><span>${k}</span><span>${v}</span></div>`).join('')}
        ${options.note ? `<div class="receipt-row"><span>Note</span><span>${esc(options.note)}</span></div>` : ''}
        <div class="receipt-foot">
          Generated by the C banking engine and stored in transactions.dat.<br>
          Educational simulation. Not a bank document.
        </div>
      </div>
      <div class="receipt-actions">
        <button class="btn btn--ghost" data-print>Print / Save PDF</button>
        <button class="btn btn--brass" data-close>Done</button>
      </div>
      <p class="receipt-notice">This receipt was produced from the executed transaction, not from a template.</p>
    `);
    const printBtn = overlay.querySelector('[data-print]');
    if (printBtn) {
      printBtn.addEventListener('click', () => printDoc(overlay.querySelector('.receipt'), 'receipt'));
    }
    const done = overlay.querySelector('[data-close]');
    if (done) done.addEventListener('click', () => {
      closeOverlay();
      render();
    });
  }

  /* ---------------- shared markup ---------------- */

  function brandBlock() {
    return `<a class="brand" href="#/" aria-label="ATM SYSTEM home">
      <span class="brand-mark">ATM</span>
      <span><span class="brand-name">SYSTEM</span><span class="brand-sub">SIMULATED BANKING</span></span>
    </a>`;
  }

  function publicLayout(inner, active = '') {
    const signedIn = !!state.token;
    return `
      <header class="topbar">
        ${brandBlock()}
        <nav class="topnav" aria-label="Primary">
          <a href="#/" class="${active === 'home' ? 'active' : ''}"${active === 'home' ? ' aria-current="page"' : ''}>Overview</a>
          <a href="#/about" class="${active === 'about' ? 'active' : ''}"${active === 'about' ? ' aria-current="page"' : ''}>The engine</a>
          ${signedIn
            ? `<a class="btn" href="#/dashboard">Dashboard</a>`
            : `<a class="btn btn--ghost" href="#/login">Sign in</a>
               <a class="btn" href="#/register">Open account</a>`}
        </nav>
      </header>
      <main id="view">${inner}</main>
      <footer class="sitefoot">
        <p>ATM SYSTEM · Academic simulation · C engine</p>
        <nav><a href="#/about">Architecture</a><a href="#/register">Open account</a><a href="#/login">Sign in</a></nav>
      </footer>`;
  }

  const RAIL_GROUPS = [
    ['Account', [
      ['dashboard', '01', 'Dashboard'], ['balance', '02', 'Balance'],
      ['history', '03', 'History'], ['mini', '04', 'Mini statement'],
    ]],
    ['Transact', [
      ['withdraw', '05', 'Withdraw'], ['deposit', '06', 'Deposit'], ['transfer', '07', 'Transfer'],
    ]],
    ['Security', [
      ['change-pin', '08', 'Change PIN'], ['settings', '09', 'Settings'],
    ]],
  ];

  function appLayout(inner, active, heading, sub) {
    const name = state.profile ? state.profile.name : 'Customer';
    const mask = state.account ? state.account.masked : '—';
    const links = RAIL_GROUPS.map(([group, items]) => `
      <div class="rail-group">
        <p>${group}</p>
        ${items.map(([key, num, label]) => `<a class="rail-link ${active === key ? 'active' : ''}" href="#/${key}"${active === key ? ' aria-current="page"' : ''}>
          <span class="num">${num}</span><span>${label}</span></a>`).join('')}
      </div>`).join('');
    return `
      <div class="shell">
        <aside class="rail" aria-label="Account menu">
          ${brandBlock()}
          <nav aria-label="Account navigation">${links}
            <div class="rail-group"><p>Reference</p>
              <a class="rail-link ${active === 'about' ? 'active' : ''}" href="#/about"${active === 'about' ? ' aria-current="page"' : ''}>
                <span class="num">10</span><span>About the project</span></a>
            </div>
          </nav>
          <div class="rail-foot">
            <div>
              <div class="rail-user">${esc(name)}</div>
              <div class="rail-acct">A/C ${esc(mask)}</div>
            </div>
            <button class="rail-logout" data-logout type="button">Sign out →</button>
          </div>
        </aside>
        <main class="workspace" id="view" tabindex="-1">
          <div class="pagebar">
            <div class="crumb">ATM SYSTEM / <b>${esc(heading || (ROUTES[active] || {}).title || '')}</b></div>
            <div class="pagebar-actions">
              <span class="chip chip--ok">Engine online</span>
              <span class="mono small muted">${today()}</span>
            </div>
          </div>
          <div class="view">${inner}</div>
        </main>
      </div>`;
  }

  function pageHead(eyebrow, title, copy) {
    return `<div class="page-head">
      <div>
        <div class="eyebrow">${esc(eyebrow)}</div>
        <h1>${title}</h1>
        ${copy ? `<p>${copy}</p>` : ''}
      </div>
    </div>`;
  }

  function emptyState(title, copy) {
    return `<div class="empty"><div class="empty-mark"></div><h3>${esc(title)}</h3><p>${esc(copy)}</p></div>`;
  }

  function txnRows(list) {
    return list.map((t) => {
      const credit = t.direction === 'credit';
      return `<tr>
        <td><span class="type-tag">${esc(t.type)}${t.related ? `<small>${esc(last4(t.related))}</small>` : ''}</span></td>
        <td class="mono small">${esc(t.date)}</td>
        <td class="ref">${esc(t.id)}</td>
        <td class="amt ${credit ? 'cr' : 'dr'}">${credit ? '+' : '−'} ${inr(t.amount)}</td>
        <td><span class="chip ${t.status === 'SUCCESS' ? 'chip--ok' : 'chip--muted'}">${esc(t.status)}</span></td>
      </tr>`;
    }).join('');
  }

  function ledgerTable(list) {
    if (!list.length) return emptyState('No entries yet', 'Your first transaction will appear here with its C-generated reference.');
    return `<div class="table-wrap"><table class="ledger">
      <thead><tr><th>Type</th><th>Date and time</th><th>Reference</th><th class="amt">Amount</th><th>Status</th></tr></thead>
      <tbody>${txnRows(list)}</tbody></table></div>`;
  }

  function kvRows(pairs) {
    return `<div class="kv">${pairs.map(([k, v]) => `<div><span class="k">${esc(k)}</span><span class="v">${v}</span></div>`).join('')}</div>`;
  }

  function accountKv() {
    const p = state.profile, a = state.account;
    if (!p || !a) return '';
    return kvRows([
      ['Customer ID', esc(p.id)],
      ['Account', esc(a.masked)],
      ['Debit card', esc(a.card_masked)],
      ['Account status', `<span class="chip ${a.status === 'Active' ? 'chip--ok' : 'chip--muted'}">${esc(a.status)}</span>`],
      ['Opened', esc(a.opened_at)],
    ]);
  }

  function requireAuth() {
    if (state.token) return true;
    go('#/login');
    return false;
  }

  /* ---------------- views: public ---------------- */

  function viewLanding() {
    shell.innerHTML = publicLayout(`
      <div class="wrap">
        <section class="hero">
          <div class="hero-copy">
            <div class="eyebrow">Simulated private banking · Est. 2026</div>
            <h1>The discipline of banking, <em>written in C.</em></h1>
            <p class="hero-lede">ATM SYSTEM is an academic banking simulation. Six services, exact paise arithmetic and a persistent ledger. One C engine powers this interface and the terminal application.</p>
            <div class="hero-actions">
              ${state.token
                ? `<a class="btn" href="#/dashboard">Go to dashboard</a>`
                : `<a class="btn" href="#/register">Open an account</a>
                   <a class="btn btn--ghost" href="#/login">Sign in to your account</a>`}
            </div>
            <div class="hero-note">
              <span><i></i> C banking engine</span>
              <span><i></i> ₹2,500 opening balance</span>
              <span><i></i> No mock data</span>
            </div>
          </div>
          <div class="atm" aria-label="Illustration of an ATM terminal">
            <div class="atm-top">
              <span class="atm-title"><span class="atm-dot"></span> ATM SYSTEM</span>
              <span class="mono">TERMINAL 01</span>
            </div>
            <div class="atm-screen">
              <div class="screen-label">AVAILABLE BALANCE</div>
              <div class="screen-amount">₹ 12,450<small>.00</small></div>
              <div class="screen-row"><span>A/C ···· 4821</span><span class="on">ACTIVE</span></div>
              <div class="screen-foot"><span>ASHA RAO · SAVINGS</span><span>SESSION SECURE</span></div>
            </div>
            <div class="atm-slot"></div>
            <div class="atm-grid">
              <div class="keypad" aria-hidden="true">
                ${[1,2,3,4,5,6,7,8,9].map((n) => `<span>${n}</span>`).join('')}
                <span>✕</span><span>0</span><span>↵</span>
              </div>
              <div class="atm-card" aria-hidden="true">
                <span class="chip"></span>
                <b>4• ···· ···· 1790</b>
                <em>DEBIT · VALID 12/30</em>
              </div>
            </div>
          </div>
        </section>
        <div class="stats-strip">
          <div><b>06</b><span>Banking modules</span></div>
          <div><b>100%</b><span>C banking core</span></div>
          <div><b>04</b><span>Persistent files</span></div>
          <div><b>13</b><span>Interface screens</span></div>
        </div>

        <section class="section" id="services">
          <div class="section-head">
            <div>
              <div class="eyebrow">The six required services</div>
              <h2>Everything a counter can do. Nothing it cannot.</h2>
            </div>
            <p>Each service runs the same C functions in both interfaces. The rules are enforced once, in the engine.</p>
          </div>
          <div class="services">
            ${[
              ['01', 'Customer registration', 'Full KYC-style details, generated customer ID, account and debit card, with a salted PBKDF2 PIN digest.', ['Unique IDs', '₹2,500 opening balance', 'Duplicate checks']],
              ['02', 'Balance enquiry', 'A precise statement of available funds, masked account number, account status and last activity.', ['Paise precision', 'Masked account', 'Status check']],
              ['03', 'Cash withdrawal', 'Cash in multiples of ₹100, capped at ₹25,000 per account each day, checked against the ledger.', ['₹100 minimum', '₹25,000 daily cap', 'Receipt']],
              ['04', 'Cash deposit', 'Credits are validated in C and written to accounts.dat and transactions.dat in one operation.', ['Positive amounts', 'Overflow guard', 'Receipt']],
              ['05', 'Money transfer', 'Recipient lookup and a write-ahead journal keep both sides of the transfer consistent, or neither.', ['Recipient check', 'Single journal', 'Shared reference']],
              ['06', 'Change ATM PIN', 'Current PIN, new PIN and confirmation. Stored as a salted PBKDF2 digest, never as text.', ['4 digits only', 'Rejects reuse', 'No PIN logging']],
            ].map(([n, title, copy, points]) => `
              <article class="service">
                <span class="service-num">${n} / MODULE</span>
                <h3>${title}</h3>
                <p>${copy}</p>
                <ul>${points.map((p) => `<li>${p}</li>`).join('')}</ul>
              </article>`).join('')}
          </div>
        </section>
      </div>

      <section class="engine">
        <div class="wrap">
          <div class="engine-inner">
            <div>
              <div class="eyebrow">One engine · two interfaces</div>
              <h2>The browser is a window. The bank is in C.</h2>
              <p>This page does not calculate a single balance. It sends a request to the local server, which passes it to the C engine. The engine validates the PIN, enforces the limits, writes the records and returns the actual result.</p>
              <ul class="engine-list">
                <li><b>01</b><span><strong>Request</strong>The interface collects input and posts it to a thin bridge. No financial logic runs in JavaScript.</span></li>
                <li><b>02</b><span><strong>C engine</strong>Structures, pointers and functions apply the banking rules with int64 paise arithmetic.</span></li>
                <li><b>03</b><span><strong>Persistent store</strong>Records are written to binary files with checksums, atomic replaces and backups.</span></li>
                <li><b>04</b><span><strong>Response</strong>The same function result feeds the web receipt and the terminal receipt.</span></li>
              </ul>
            </div>
            <div class="file-panel">
              <h3>Persistent ledger · data/</h3>
              <div class="file-row"><span><i>●</i>customers.dat</span><span>profiles, IDs, cards</span></div>
              <div class="file-row"><span><i>●</i>accounts.dat</span><span>salted PIN digest, balance</span></div>
              <div class="file-row"><span><i>●</i>transactions.dat</span><span>complete ledger</span></div>
              <div class="file-row"><span><i>●</i>recovery.dat</span><span>transfer journal</span></div>
              <div class="file-row"><span><i>●</i>.bak files</span><span>previous consistent copy</span></div>
              <div style="margin-top:20px"><span class="mono small" style="color:rgba(243,240,232,.55)">int64_t balance_paise · 1 rupee = 100 paise</span></div>
            </div>
          </div>
        </div>
      </section>

      <div class="wrap">
        <section class="section section--tight">
          <div class="disclaimer">
            <span class="mono-label">Limitations</span>
            <div>
              <h3>An academic simulation, not a bank.</h3>
              <p>PINs use PBKDF2-HMAC-SHA256 with a random salt, but data is stored unencrypted on the local disk, the transport is a local HTTP bridge without TLS, and there is no regulatory compliance, audit trail or real money. Do not use real banking credentials in this project.</p>
            </div>
          </div>
        </section>
      </div>
    `, 'home');
  }

  function viewRegister() {
    if (state.token) { go('#/dashboard'); return; }
    shell.innerHTML = publicLayout(`
      <div class="auth">
        <div class="auth-form-side">
          <div class="auth-form">
            <div class="eyebrow">New customer · simulated KYC</div>
            <h1>Open an account.</h1>
            <p>Your customer ID, account number and debit card are generated by the C engine. The opening balance is fixed at ₹2,500.</p>
            <div class="form-error" id="reg-error" role="alert"></div>
            <form id="reg-form" novalidate>
              <div class="form-grid">
                <div class="field field--full">
                  <label for="reg-name">Full name</label>
                  <input class="input" id="reg-name" name="name" autocomplete="name" required minlength="3" maxlength="63" placeholder="Asha Rao">
                </div>
                <div class="field">
                  <label for="reg-dob">Date of birth</label>
                  <input class="input input--mono" id="reg-dob" name="dob" type="date" required>
                </div>
                <div class="field">
                  <label for="reg-mobile">Mobile number</label>
                  <input class="input input--mono" id="reg-mobile" name="mobile" inputmode="numeric" pattern="[6-9][0-9]{9}" maxlength="10" required placeholder="9876543210">
                </div>
                <div class="field field--full">
                  <label for="reg-email">Email address</label>
                  <input class="input" id="reg-email" name="email" type="email" autocomplete="email" required placeholder="asha@example.com">
                </div>
                <div class="field field--full">
                  <label for="reg-address">Residential address</label>
                  <textarea class="input" id="reg-address" name="address" required minlength="10" maxlength="160" placeholder="Flat / street / city"></textarea>
                </div>
                <div class="field">
                  <label for="reg-pin">Choose a 4-digit PIN</label>
                  <input class="input input--mono" id="reg-pin" name="pin" type="password" inputmode="numeric" pattern="[0-9]{4}" maxlength="4" required autocomplete="new-password">
                </div>
                <div class="field">
                  <label for="reg-pin2">Confirm PIN</label>
                  <input class="input input--mono" id="reg-pin2" name="pin2" type="password" inputmode="numeric" pattern="[0-9]{4}" maxlength="4" required autocomplete="new-password">
                </div>
              </div>
              <div class="form-actions">
                <button class="btn" type="submit" id="reg-submit">Create account</button>
                <p class="form-note">Already registered? <a href="#/login" style="text-decoration:underline">Sign in</a>.</p>
              </div>
            </form>
          </div>
        </div>
        <aside class="auth-aside">
          <div class="eyebrow" style="color:var(--brass-soft)">What the engine creates</div>
          <h2>A complete account record.</h2>
          <p>Registration is a single C function. It validates every field, checks for duplicates and writes both files before it answers.</p>
          <ul class="auth-facts">
            <li><b>01</b>Customer ID, 12-digit account and 16-digit debit card, checked for uniqueness.</li>
            <li><b>02</b>A random salt and PBKDF2 digest of your PIN. The PIN itself is never stored.</li>
            <li><b>03</b>An opening balance of ₹2,500 written to accounts.dat.</li>
            <li><b>04</b>No PIN is shown again — only the account details.</li>
          </ul>
        </aside>
      </div>
    `, 'register');

    const form = document.getElementById('reg-form');
    const errorBox = document.getElementById('reg-error');
    const submit = document.getElementById('reg-submit');
    let busy = false;
    form.addEventListener('submit', async (e) => {
      e.preventDefault();
      if (busy) return;
      clearError(errorBox);
      const f = new FormData(form);
      const pin = String(f.get('pin') || '');
      const pin2 = String(f.get('pin2') || '');
      if (pin !== pin2) { showError(errorBox, 'The two PIN entries do not match.'); return; }
      if (!/^[0-9]{4}$/.test(pin)) { showError(errorBox, 'The PIN must be exactly 4 digits.'); return; }
      busy = true;
      btnBusy(submit, true, 'Opening account…');
      const r = await api('REGISTER',
        [String(f.get('name') || ''), String(f.get('dob') || ''), String(f.get('mobile') || ''),
         String(f.get('email') || ''), String(f.get('address') || ''), pin]);
      busy = false;
      btnBusy(submit, false);
      if (!r.ok) { showError(errorBox, r.error || 'Registration failed.'); return; }
      setSession(r);
      history.replaceState(null, '', '#/dashboard');
      openOverlay(`
        <div class="receipt">
          <div class="receipt-brand">
            <div><b>ATM SYSTEM</b><span>Account welcome slip</span></div>
            <em>${esc(r.customer.created_at.split(' ')[0])}</em>
          </div>
          <div class="receipt-status">Account opened · ${esc(r.account.status)}</div>
          <div class="receipt-amount">₹ 2,500.00</div>
          <div class="receipt-row"><span>Customer</span><span>${esc(r.customer.name)}</span></div>
          <div class="receipt-row"><span>Customer ID</span><span>${esc(r.customer.id)}</span></div>
          <div class="receipt-row"><span>Account number</span><span>${esc(r.customer.account)}</span></div>
          <div class="receipt-row"><span>Debit card</span><span>${esc(r.customer.card)}</span></div>
          <div class="receipt-row"><span>Opening balance</span><span>${inr(r.account.balance)}</span></div>
          <div class="receipt-foot">Your PIN was hashed before storage and is not shown again.<br>Keep these details. Educational simulation only.</div>
        </div>
        <div class="receipt-actions">
          <button class="btn btn--ghost" data-print>Print / Save PDF</button>
          <button class="btn btn--brass" id="welcome-continue">Continue to dashboard</button>
        </div>
      `, 'Account welcome slip');
      overlay.querySelector('[data-print]').addEventListener('click', () => printDoc(overlay.querySelector('.receipt'), 'receipt'));
      document.getElementById('welcome-continue').addEventListener('click', () => {
        closeOverlay();
        state.profile = r.customer;
        state.account = r.account;
        go('#/dashboard');
      });
    });
  }

  function viewLogin() {
    if (state.token) { go('#/dashboard'); return; }
    shell.innerHTML = publicLayout(`
      <div class="auth">
        <div class="auth-form-side">
          <div class="auth-form" style="max-width:460px">
            <div class="eyebrow">Secure access</div>
            <h1>Sign in.</h1>
            <p>Use your account number or debit card and your 4-digit ATM PIN. Three failed attempts lock the account for 60 seconds.</p>
            <div class="form-error" id="login-error" role="alert"></div>
            <form id="login-form" novalidate>
              <div class="field" style="margin-bottom:18px">
                <label for="login-account">Account number or debit card</label>
                <input class="input input--mono" id="login-account" name="account" inputmode="numeric" autocomplete="username" maxlength="16" required placeholder="12-digit account number">
              </div>
              <div class="field">
                <label for="login-pin">4-digit ATM PIN</label>
                <input class="input input--mono" id="login-pin" name="pin" type="password" inputmode="numeric" maxlength="4" autocomplete="current-password" required placeholder="••••">
              </div>
              <div class="pin-pad" role="group" aria-label="PIN keypad">
                ${[1,2,3,4,5,6,7,8,9].map((n) => `<button type="button" data-key="${n}">${n}</button>`).join('')}
                <button type="button" data-key="clear">CLEAR</button>
                <button type="button" data-key="0">0</button>
                <button type="button" data-key="back" aria-label="Delete last digit">⌫</button>
              </div>
              <div class="form-actions">
                <button class="btn" type="submit" id="login-submit">Sign in</button>
                <p class="form-note">No account? <a href="#/register" style="text-decoration:underline">Open one</a>.</p>
              </div>
            </form>
          </div>
        </div>
        <aside class="auth-aside">
          <div class="eyebrow" style="color:var(--brass-soft)">Security notice</div>
          <h2>Hashed, never echoed.</h2>
          <p>The C engine compares a PBKDF2-HMAC-SHA256 digest with a constant-time check. Wrong PINs are counted in accounts.dat.</p>
          <ul class="auth-facts">
            <li><b>01</b>Your PIN never appears in a JSON response or a log line.</li>
            <li><b>02</b>Sessions are held by the C engine and end when you sign out.</li>
            <li><b>03</b>This is a simulation. Never enter a real banking PIN.</li>
          </ul>
        </aside>
      </div>
    `, 'login');

    const form = document.getElementById('login-form');
    const errorBox = document.getElementById('login-error');
    const submit = document.getElementById('login-submit');
    const pin = document.getElementById('login-pin');
    const pad = document.querySelector('.pin-pad');
    if (pad) {
      pad.addEventListener('click', (e) => {
        const b = e.target.closest('button[data-key]');
        if (!b) return;
        const k = b.dataset.key;
        if (k === 'clear') pin.value = '';
        else if (k === 'back') pin.value = pin.value.slice(0, -1);
        else if (pin.value.length < 4) pin.value += k;
        pin.focus();
      });
    }
    let busy = false;
    form.addEventListener('submit', async (e) => {
      e.preventDefault();
      if (busy) return;
      clearError(errorBox);
      const account = document.getElementById('login-account').value.trim();
      if (!account || !/^[0-9]{4}$/.test(pin.value)) {
        showError(errorBox, 'Enter your account number and 4-digit PIN.');
        return;
      }
      busy = true;
      btnBusy(submit, true, 'Signing in…');
      const r = await api('LOGIN', [account, pin.value]);
      busy = false;
      btnBusy(submit, false);
      pin.value = '';
      if (!r.ok) { showError(errorBox, r.error || 'Sign in failed.'); return; }
      setSession(r);
      toast('Signed in as ' + r.customer.name + '.', 'ok');
      go('#/dashboard');
    });
  }

  function viewAbout() {
    const inner = `
      <div class="wrap" style="padding-top:52px;padding-bottom:70px">
        <div class="eyebrow">Project reference</div>
        <h1 style="font-size:clamp(36px,4.4vw,58px);font-weight:300;margin:16px 0 10px">How ATM SYSTEM is built.</h1>
        <p style="color:var(--grey-ink);max-width:62ch">An academic C programming project with two interfaces over one banking engine: a terminal application and this website.</p>

        <div class="about-grid" style="margin-top:44px">
          <div>
            <h2>The C engine</h2>
            <p>All banking rules live in the C modules under <span class="mono">src/</span>: registration, authentication, withdrawal, deposit, transfer, ledger queries and receipts. Money is stored as <span class="mono">int64_t</span> paise so no floating point touches a balance.</p>
            <p>The website is served by a small local bridge. It forwards each request to the C engine over a private line protocol and returns the engine's JSON. The bridge holds no balances and applies no rules.</p>
            <table class="arch">
              <tr><td>Browser</td><td>web/ — HTML, CSS and interface JavaScript only</td></tr>
              <tr><td>Bridge</td><td>server/server.py — transport only, no banking logic</td></tr>
              <tr><td>Engine</td><td>bin/atm_api — same C functions as the terminal</td></tr>
              <tr><td>Storage</td><td>data/*.dat — checksummed binary records with .bak copies</td></tr>
              <tr><td>Terminal</td><td>bin/atm — interactive menu, shared modules</td></tr>
            </table>

            <h2 style="margin-top:40px">Data storage design</h2>
            <p>Each file starts with a magic marker, version, record count and a checksum. Writes go to a temporary file and are renamed into place; the previous copy is kept as <span class="mono">.bak</span>. A transfer writes its intent to <span class="mono">recovery.dat</span> before either balance changes, so an interrupted transfer can be repaired at the next start.</p>

            <h2 style="margin-top:40px">C concepts used</h2>
            <div class="concept-list">
              ${['Structures and enums', 'Function modules and headers', 'Pointers to records', 'Fixed arrays with bounds checks', 'String handling with safe copies',
                 'Switch-based menus', 'Loops for ledgers and pagination', 'Binary file handling', 'Random salts and PBKDF2 hashing', 'Input validation and error codes',
                 'Integer paise arithmetic', 'Write-ahead journal and rollback'].map((c) => `<div>${c}</div>`).join('')}
            </div>
          </div>
          <aside>
            <div class="card">
              <div class="card-head"><h2>Known limitations</h2></div>
              <ul class="limit-list">
                <li>Data files are not encrypted. Anyone with disk access can read them.</li>
                <li>The local bridge has no TLS and no production authentication layer.</li>
                <li>Sessions live in engine memory and end when the server restarts.</li>
                <li>The simulation is single-branch and has no admin, statements of charges or interest.</li>
                <li>Concurrent terminal and web writers are not coordinated with file locks.</li>
                <li>This is not a bank and must not hold real money or real PINs.</li>
              </ul>
            </div>
            <div class="card" style="margin-top:20px">
              <div class="card-head"><h2>Run it yourself</h2></div>
              <p class="small muted">Compile the engine and start the bridge from the project folder.</p>
              <div class="mono small" style="background:#eae5d8;padding:14px;margin-top:12px;line-height:2">make<br>./bin/atm<br>python3 server/server.py</div>
              <p class="small muted" style="margin-top:12px">Open <span class="mono">http://localhost:3000</span>. The terminal and the website share <span class="mono">data/</span>.</p>
            </div>
          </aside>
        </div>
      </div>`;
    if (state.token) shell.innerHTML = appLayout(inner, 'about', 'About the project');
    else shell.innerHTML = publicLayout(inner, 'about');
  }

  /* ---------------- views: app ---------------- */

  async function viewDashboard(seq) {
    if (!requireAuth()) return;
    shell.innerHTML = appLayout(`<div class="loading">Reading the ledger…</div>`, 'dashboard', 'Dashboard');
    const [stats, mini] = await Promise.all([api('STATS'), api('MINI')]);
    if (seq !== renderSeq || !requireAuth()) return;
    if (!stats.ok) {
      shell.innerHTML = appLayout(`<div class="card">${emptyState('Could not load the account', stats.error || 'Try again.')}</div>`, 'dashboard', 'Dashboard');
      return;
    }
    state.stats = stats;
    state.account = stats.account;
    const recent = (mini.ok ? mini.transactions : []).slice(0, 5);
    const used = stats.withdrawn_today_paise || 0;
    const limit = stats.daily_limit_paise || 2500000;
    const usedPct = Math.min(100, Math.round((used / limit) * 100));
    shell.innerHTML = appLayout(`
      ${pageHead('Account overview', `${greeting()}, ${esc((stats.name || '').split(' ')[0] || 'customer')}.`,
        'Your balance, recent movement and the account record held in the C engine.')}
      <div class="balance-panel">
        <div class="mono-label">Available balance</div>
        <div class="amount">${inr(stats.balance)}</div>
        <div class="balance-meta">
          <div>Account<b>${esc(stats.account.masked)}</b></div>
          <div>Debit card<b>${esc(stats.account.card_masked)}</b></div>
          <div>Status<b>${esc(stats.account.status)}</b></div>
          <div>Daily withdrawal left<b>${inr(stats.daily_remaining)}</b></div>
        </div>
        <div class="balance-actions">
          <a class="btn btn--light" href="#/withdraw">Withdraw cash</a>
          <a class="btn btn--light" href="#/deposit">Deposit</a>
          <a class="btn btn--light" href="#/transfer">Transfer</a>
        </div>
      </div>

      <div class="grid-3" style="margin-bottom:24px">
        <div class="stat stat--emerald"><span>Total credits</span><b>${inr(stats.total_deposits)}</b></div>
        <div class="stat"><span>Total debits</span><b>${inr(stats.total_withdrawals)}</b></div>
        <div class="stat"><span>Ledger entries</span><b>${stats.transaction_count}</b></div>
      </div>

      <div class="card" style="margin-bottom:24px">
        <div class="card-head"><h2>Recent activity</h2><a href="#/history">Full history</a></div>
        ${ledgerTable(recent)}
      </div>

      <div class="grid-2">
        <div class="card">
          <div class="card-head"><h2>Account record</h2><a href="#/settings">Settings</a></div>
          ${accountKv()}
        </div>
        <div class="card">
          <div class="card-head"><h2>Today's cash limit</h2><span class="mono small muted">${usedPct}% used</span></div>
          <div style="height:6px;background:#e4dfd3;position:relative"><span style="position:absolute;inset:0 auto 0 0;width:${usedPct}%;background:var(--emerald)"></span></div>
          <div class="kv" style="margin-top:14px">
            <div><span class="k">Withdrawn today</span><span class="v">${inr(stats.withdrawn_today)}</span></div>
            <div><span class="k">Daily limit</span><span class="v">${inr(stats.daily_limit)}</span></div>
            <div><span class="k">Last activity</span><span class="v">${esc(stats.account.last_txn)}</span></div>
          </div>
        </div>
      </div>
    `, 'dashboard', 'Dashboard');
  }

  async function viewBalance(seq) {
    if (!requireAuth()) return;
    shell.innerHTML = appLayout(`<div class="loading">Reading the ledger…</div>`, 'balance', 'Balance enquiry');
    const r = await api('BALANCE');
    if (seq !== renderSeq || !requireAuth()) return;
    if (!r.ok) {
      shell.innerHTML = appLayout(`<div class="card">${emptyState('Balance unavailable', r.error || 'Try again.')}</div>`, 'balance', 'Balance enquiry');
      return;
    }
    const used = r.withdrawn_today_paise || 0;
    const pct = Math.min(100, Math.round((used / r.daily_limit_paise) * 100));
    const remaining = r.daily_remaining;
    shell.innerHTML = appLayout(`
      ${pageHead('Balance enquiry', 'What the engine holds.', 'A read-only view. The C function returns the balance, masked identifiers and the account state.')}
      <div class="grid-2">
        <div class="balance-panel" style="margin-bottom:0">
          <div class="mono-label">Available balance</div>
          <div class="amount">${inr(r.balance)}</div>
          <div class="balance-meta">
            <div>Customer<b>${esc(r.name)}</b></div>
            <div>Account<b>${esc(r.account_masked)}</b></div>
            <div>Card<b>${esc(r.card_masked)}</b></div>
          </div>
          <div class="balance-actions">
            <a class="btn btn--light" href="#/withdraw">Withdraw</a>
            <a class="btn btn--light" href="#/mini">Mini statement</a>
          </div>
        </div>
        <div class="stack">
          <div class="card">
            <div class="card-head"><h2>Account state</h2><span class="chip ${r.status === 'Active' ? 'chip--ok' : 'chip--muted'}">${esc(r.status)}</span></div>
            ${kvRows([
              ['Account number', esc(r.account)],
              ['Last transaction', esc(r.last_txn)],
              ['Daily limit', inr(r.daily_limit)],
              ['Withdrawn today', inr(r.withdrawn_today)],
              ['Limit remaining', inr(remaining)],
            ])}
          </div>
          <div class="card">
            <div class="card-head"><h2>Cash limit</h2><span class="mono small muted">${pct}% used</span></div>
            <div style="height:6px;background:#e4dfd3;position:relative"><span style="position:absolute;inset:0 auto 0 0;width:${pct}%;background:var(--emerald)"></span></div>
            <p class="small muted" style="margin-top:12px">The daily limit resets on the first withdrawal of a new date. The check runs inside the withdrawal function.</p>
          </div>
        </div>
      </div>
    `, 'balance', 'Balance enquiry');
  }

  async function viewWithdraw(seq) {
    if (!requireAuth()) return;
    shell.innerHTML = appLayout(`<div class="loading">Opening the cash service…</div>`, 'withdraw', 'Cash withdrawal');
    const b = await api('BALANCE');
    if (seq !== renderSeq || !requireAuth()) return;
    if (!b.ok) { toast(b.error, 'err'); return; }
    let amount = '';
    let stage = 'form';

    function paint() {
      shell.innerHTML = appLayout(`
        ${pageHead('Cash service', 'Withdraw cash.', 'Multiples of ₹100 only, minimum ₹100, maximum ₹25,000 per account per day. The engine checks each rule.')}
        <div class="op-grid">
          <div class="op-form">
            <div class="form-error" id="wd-error" role="alert"></div>
            <form id="wd-form" novalidate>
              <div class="field">
                <label for="wd-amount">Amount to withdraw <span>Available ${inr(b.balance)}</span></label>
                <div class="amount-field"><span>₹</span><input id="wd-amount" class="mono" inputmode="numeric" autocomplete="off" placeholder="0" value="${esc(amount)}"></div>
              </div>
              <div class="quick-amounts">
                ${[500, 1000, 2000, 5000].map((v) => `<button type="button" data-quick="${v}">₹ ${v.toLocaleString('en-IN')}</button>`).join('')}
              </div>
              <div class="review ${stage === 'review' ? 'show' : ''}" id="wd-review">
                <div class="review-row"><span>Amount</span><strong>₹ ${Number(amount || 0).toLocaleString('en-IN', { minimumFractionDigits: 2 })}</strong></div>
                <div class="review-row"><span>Available balance</span><strong>${inr(b.balance)}</strong></div>
                <div class="review-row"><span>Daily limit remaining</span><strong>${inr(b.daily_remaining)}</strong></div>
                <p class="small muted" style="margin-top:10px">The balance is not adjusted in the browser. The C engine will validate and execute this request.</p>
                <div class="review-actions">
                  <button class="btn" type="button" id="wd-confirm">Confirm withdrawal</button>
                  <button class="btn btn--ghost" type="button" id="wd-back">Edit amount</button>
                </div>
              </div>
              <div class="form-actions" ${stage === 'review' ? 'style="display:none"' : ''}>
                <button class="btn" type="submit" id="wd-review-btn">Review withdrawal</button>
                <p class="form-note">Cash is presented as a printed receipt in this simulation.</p>
              </div>
            </form>
          </div>
          <aside class="op-aside" aria-label="Withdrawal rules">
            <h2>Withdrawal rules</h2>
            <p>These checks are implemented once, in <span class="mono">account_withdraw()</span>, and apply to both interfaces.</p>
            <ul class="rules">
              <li>Minimum ₹100, multiples of ₹100.</li>
              <li>Sufficient available balance.</li>
              <li>Daily cap of ₹25,000 per account.</li>
              <li>Every success is written to transactions.dat.</li>
            </ul>
            <div class="card" style="margin-top:22px">
              <div class="mono-label">Today</div>
              <div class="kv" style="margin-top:8px">
                <div><span class="k">Balance</span><span class="v">${inr(b.balance)}</span></div>
                <div><span class="k">Limit remaining</span><span class="v">${inr(b.daily_remaining)}</span></div>
              </div>
            </div>
          </aside>
        </div>
      `, 'withdraw', 'Cash withdrawal');
      wire();
    }

    function wire() {
      const form = document.getElementById('wd-form');
      const input = document.getElementById('wd-amount');
      const errorBox = document.getElementById('wd-error');
      const review = document.getElementById('wd-review');
      const reviewBtn = document.getElementById('wd-review-btn');
      document.querySelectorAll('[data-quick]').forEach((btn) => {
        btn.addEventListener('click', () => { input.value = btn.dataset.quick; input.focus(); });
      });
      form.addEventListener('submit', (e) => {
        e.preventDefault();
        clearError(errorBox);
        amount = input.value.trim();
        if (!/^\d+(\.\d{1,2})?$/.test(amount) || Number(amount) <= 0) {
          showError(errorBox, 'Enter a valid amount, for example 500.');
          return;
        }
        stage = 'review';
        paint();
      });
      document.getElementById('wd-back').addEventListener('click', () => { stage = 'form'; paint(); });
      document.getElementById('wd-confirm').addEventListener('click', async () => {
        clearError(errorBox);
        const btn = document.getElementById('wd-confirm');
        btnBusy(btn, true, 'Dispensing…');
        const r = await api('WITHDRAW', [amount]);
        btnBusy(btn, false);
        if (!r.ok) { showError(errorBox, r.error || 'Withdrawal failed.'); return; }
        showReceipt(r);
      });
    }
    paint();
  }

  async function viewDeposit(seq) {
    if (!requireAuth()) return;
    shell.innerHTML = appLayout(`<div class="loading">Opening the deposit service…</div>`, 'deposit', 'Cash deposit');
    const b = await api('BALANCE');
    if (seq !== renderSeq || !requireAuth()) return;
    if (!b.ok) { toast(b.error, 'err'); return; }
    let amount = '';
    let stage = 'form';

    function paint() {
      shell.innerHTML = appLayout(`
        ${pageHead('Deposit service', 'Credit your account.', 'The engine accepts positive amounts only and records every successful credit in the shared ledger.')}
        <div class="op-grid">
          <div class="op-form">
            <div class="form-error" id="dp-error" role="alert"></div>
            <form id="dp-form" novalidate>
              <div class="field">
                <label for="dp-amount">Amount to deposit <span>Balance ${inr(b.balance)}</span></label>
                <div class="amount-field"><span>₹</span><input id="dp-amount" class="mono" inputmode="numeric" autocomplete="off" placeholder="0" value="${esc(amount)}"></div>
              </div>
              <div class="quick-amounts">
                ${[500, 1000, 2500, 5000].map((v) => `<button type="button" data-quick="${v}">₹ ${v.toLocaleString('en-IN')}</button>`).join('')}
              </div>
              <div class="review ${stage === 'review' ? 'show' : ''}" id="dp-review">
                <div class="review-row"><span>Amount</span><strong>₹ ${Number(amount || 0).toLocaleString('en-IN', { minimumFractionDigits: 2 })}</strong></div>
                <div class="review-row"><span>Account</span><strong>${esc(b.account_masked)}</strong></div>
                <p class="small muted" style="margin-top:10px">The credit is applied by the C engine. Your browser does not add amounts.</p>
                <div class="review-actions">
                  <button class="btn" type="button" id="dp-confirm">Confirm deposit</button>
                  <button class="btn btn--ghost" type="button" id="dp-back">Edit amount</button>
                </div>
              </div>
              <div class="form-actions" ${stage === 'review' ? 'style="display:none"' : ''}>
                <button class="btn" type="submit" id="dp-review-btn">Review deposit</button>
                <p class="form-note">Money is simulated. No real funds move.</p>
              </div>
            </form>
          </div>
          <aside class="op-aside" aria-label="Deposit rules">
            <h2>Deposit rules</h2>
            <p>Implemented in <span class="mono">account_deposit()</span>.</p>
            <ul class="rules">
              <li>Amount must be greater than zero.</li>
              <li>Maximum ₹5,00,000 per transaction.</li>
              <li>Overflow is checked with int64 limits.</li>
              <li>Every success creates a ledger entry.</li>
            </ul>
          </aside>
        </div>
      `, 'deposit', 'Cash deposit');
      wire();
    }

    function wire() {
      const form = document.getElementById('dp-form');
      const input = document.getElementById('dp-amount');
      const errorBox = document.getElementById('dp-error');
      document.querySelectorAll('[data-quick]').forEach((btn) => {
        btn.addEventListener('click', () => { input.value = btn.dataset.quick; input.focus(); });
      });
      form.addEventListener('submit', (e) => {
        e.preventDefault();
        clearError(errorBox);
        amount = input.value.trim();
        if (!/^\d+(\.\d{1,2})?$/.test(amount) || Number(amount) <= 0) {
          showError(errorBox, 'Enter a valid amount greater than zero.');
          return;
        }
        stage = 'review';
        paint();
      });
      document.getElementById('dp-back').addEventListener('click', () => { stage = 'form'; paint(); });
      document.getElementById('dp-confirm').addEventListener('click', async () => {
        clearError(errorBox);
        const btn = document.getElementById('dp-confirm');
        btnBusy(btn, true, 'Crediting…');
        const r = await api('DEPOSIT', [amount]);
        btnBusy(btn, false);
        if (!r.ok) { showError(errorBox, r.error || 'Deposit failed.'); return; }
        showReceipt(r);
      });
    }
    paint();
  }

  async function viewTransfer(seq) {
    if (!requireAuth()) return;
    shell.innerHTML = appLayout(`<div class="loading">Opening the transfer service…</div>`, 'transfer', 'Money transfer');
    const b = await api('BALANCE');
    if (seq !== renderSeq || !requireAuth()) return;
    if (!b.ok) { toast(b.error, 'err'); return; }
    let recipient = null;
    let amount = '';
    let stage = 'form';

    function paint() {
      shell.innerHTML = appLayout(`
        ${pageHead('Transfer service', 'Move money between accounts.', 'Verify the recipient first. The engine then applies both sides in one journalled operation.')}
        <div class="op-grid">
          <div class="op-form">
            <div class="form-error" id="tr-error" role="alert"></div>
            <form id="tr-form" novalidate>
              <div class="field">
                <label for="tr-account">Recipient account number</label>
                <div style="display:flex;gap:8px;flex-wrap:wrap">
                  <input class="input input--mono" id="tr-account" inputmode="numeric" maxlength="12" placeholder="12-digit account number" style="flex:1;min-width:200px" value="${recipient ? esc(recipient.account) : ''}" ${recipient ? 'readonly' : ''}>
                  ${recipient ? '' : '<button class="btn btn--ghost btn--sm" type="button" id="tr-verify">Verify account</button>'}
                </div>
              </div>
              <div class="recipient-card ${recipient ? 'show' : ''}" id="tr-card">
                <div><span class="mono small muted">RECIPIENT VERIFIED</span><b>${recipient ? esc(recipient.name) : ''}</b></div>
                <span class="chip chip--ok">${recipient ? esc(recipient.status) : ''}</span>
              </div>
              <div class="field" style="margin-top:20px">
                <label for="tr-amount">Amount to transfer <span>Available ${inr(b.balance)}</span></label>
                <div class="amount-field"><span>₹</span><input id="tr-amount" class="mono" inputmode="numeric" autocomplete="off" placeholder="0" value="${esc(amount)}"></div>
              </div>
              <div class="quick-amounts">
                ${[500, 1000, 2500, 5000].map((v) => `<button type="button" data-quick="${v}">₹ ${v.toLocaleString('en-IN')}</button>`).join('')}
              </div>
              <div class="review ${stage === 'review' ? 'show' : ''}" id="tr-review">
                <div class="review-row"><span>Recipient</span><strong>${recipient ? esc(recipient.name) : ''}</strong></div>
                <div class="review-row"><span>Account</span><strong>${recipient ? esc(recipient.account) : ''}</strong></div>
                <div class="review-row"><span>Amount</span><strong>₹ ${Number(amount || 0).toLocaleString('en-IN', { minimumFractionDigits: 2 })}</strong></div>
                <p class="small muted" style="margin-top:10px">Both balances are written together. If any step fails, the journal restores both accounts.</p>
                <div class="review-actions">
                  <button class="btn" type="button" id="tr-confirm">Confirm transfer</button>
                  <button class="btn btn--ghost" type="button" id="tr-back">Edit</button>
                </div>
              </div>
              <div class="form-actions" ${stage === 'review' ? 'style="display:none"' : ''}>
                <button class="btn" type="submit" id="tr-review-btn">Review transfer</button>
                <p class="form-note">A shared transaction reference is created for both accounts.</p>
              </div>
            </form>
          </div>
          <aside class="op-aside" aria-label="Transfer integrity">
            <h2>Transfer integrity</h2>
            <p>The C function writes the intent to <span class="mono">recovery.dat</span> before it touches either balance.</p>
            <ul class="rules">
              <li>Recipient must exist and be active.</li>
              <li>You cannot transfer to your own account.</li>
              <li>Amount cannot exceed the available balance.</li>
              <li>An interrupted transfer is repaired at next start.</li>
            </ul>
            <div class="card" style="margin-top:22px">
              <div class="mono-label">Your position</div>
              <div class="kv" style="margin-top:8px">
                <div><span class="k">Balance</span><span class="v">${inr(b.balance)}</span></div>
                <div><span class="k">Account</span><span class="v">${esc(b.account_masked)}</span></div>
              </div>
            </div>
          </aside>
        </div>
      `, 'transfer', 'Money transfer');
      wire();
    }

    function wire() {
      const form = document.getElementById('tr-form');
      const errorBox = document.getElementById('tr-error');
      const accountInput = document.getElementById('tr-account');
      const amountInput = document.getElementById('tr-amount');
      const verify = document.getElementById('tr-verify');

      if (verify) {
        verify.addEventListener('click', async () => {
          clearError(errorBox);
          const target = accountInput.value.trim();
          if (!/^[0-9]{12}$/.test(target)) { showError(errorBox, 'Enter the 12-digit recipient account number.'); return; }
          btnBusy(verify, true, 'Checking…');
          const r = await api('LOOKUP', [target]);
          btnBusy(verify, false);
          if (!r.ok) { showError(errorBox, r.error || 'Recipient not found.'); return; }
          recipient = r;
          amount = amountInput.value;
          paint();
        });
      }
      document.querySelectorAll('[data-quick]').forEach((btn) => {
        btn.addEventListener('click', () => { amountInput.value = btn.dataset.quick; amountInput.focus(); });
      });
      form.addEventListener('submit', (e) => {
        e.preventDefault();
        clearError(errorBox);
        if (!recipient) { showError(errorBox, 'Verify the recipient account first.'); return; }
        amount = amountInput.value.trim();
        if (!/^\d+(\.\d{1,2})?$/.test(amount) || Number(amount) <= 0) {
          showError(errorBox, 'Enter a valid amount greater than zero.');
          return;
        }
        stage = 'review';
        paint();
      });
      document.getElementById('tr-back').addEventListener('click', () => { stage = 'form'; paint(); });
      document.getElementById('tr-confirm').addEventListener('click', async () => {
        clearError(errorBox);
        const btn = document.getElementById('tr-confirm');
        btnBusy(btn, true, 'Transferring…');
        const r = await api('TRANSFER', [recipient.account, amount]);
        btnBusy(btn, false);
        if (!r.ok) { showError(errorBox, r.error || 'Transfer failed.'); return; }
        showReceipt(r);
      });
    }
    paint();
  }

  function viewChangePin() {
    if (!requireAuth()) return;
    shell.innerHTML = appLayout(`
      ${pageHead('Security', 'Change your ATM PIN.', 'The current PIN is verified in C. The new PIN is hashed with a fresh salt before it is written.')}
      <div class="op-grid">
        <div class="op-form" style="max-width:560px">
          <div class="form-error" id="pin-error" role="alert"></div>
          <form id="pin-form" novalidate>
            <div class="field" style="margin-bottom:18px">
              <label for="pin-cur">Current PIN</label>
              <input class="input input--mono" id="pin-cur" type="password" inputmode="numeric" maxlength="4" autocomplete="current-password" required placeholder="••••">
            </div>
            <div class="form-grid">
              <div class="field">
                <label for="pin-new">New PIN</label>
                <input class="input input--mono" id="pin-new" type="password" inputmode="numeric" maxlength="4" autocomplete="new-password" required placeholder="••••">
              </div>
              <div class="field">
                <label for="pin-confirm">Confirm new PIN</label>
                <input class="input input--mono" id="pin-confirm" type="password" inputmode="numeric" maxlength="4" autocomplete="new-password" required placeholder="••••">
              </div>
            </div>
            <div class="form-actions">
              <button class="btn" type="submit" id="pin-submit">Update PIN</button>
              <p class="form-note">Exactly 4 digits. Must differ from the current PIN and must not repeat one digit.</p>
            </div>
          </form>
        </div>
        <aside class="op-aside" aria-label="How the PIN is stored">
          <h2>How it is stored</h2>
          <p>A random 16-character salt and a PBKDF2-HMAC-SHA256 digest are written to accounts.dat. The PIN itself never reaches the file.</p>
          <ul class="rules">
            <li>The C function checks the current PIN first.</li>
            <li>Confirmation must match exactly.</li>
            <li>The same PIN is rejected.</li>
            <li>No PIN is written to logs or responses.</li>
          </ul>
        </aside>
      </div>
    `, 'change-pin', 'Change PIN');

    const form = document.getElementById('pin-form');
    const errorBox = document.getElementById('pin-error');
    const submit = document.getElementById('pin-submit');
    let busy = false;
    form.addEventListener('submit', async (e) => {
      e.preventDefault();
      if (busy) return;
      clearError(errorBox);
      const cur = document.getElementById('pin-cur').value;
      const next = document.getElementById('pin-new').value;
      const confirm = document.getElementById('pin-confirm').value;
      if (!/^[0-9]{4}$/.test(cur) || !/^[0-9]{4}$/.test(next) || !/^[0-9]{4}$/.test(confirm)) {
        showError(errorBox, 'All three PIN fields must contain exactly 4 digits.');
        return;
      }
      if (next !== confirm) { showError(errorBox, 'The two new PIN entries do not match.'); return; }
      busy = true;
      btnBusy(submit, true, 'Updating…');
      const r = await api('CHANGE_PIN', [cur, next, confirm]);
      busy = false;
      btnBusy(submit, false);
      form.reset();
      if (!r.ok) { showError(errorBox, r.error || 'PIN change failed.'); return; }
      toast('ATM PIN changed. Use the new PIN next time.', 'ok');
    });
  }

  const historyState = { page: 1, filters: { type: '0', from: '', to: '', min: '', max: '' } };

  async function viewHistory(seq) {
    if (!requireAuth()) return;
    shell.innerHTML = appLayout(`<div class="loading">Querying transactions.dat…</div>`, 'history', 'Transaction history');
    const f = historyState.filters;
    const r = await api('HISTORY', [f.type, f.from, f.to, f.min, f.max, String(historyState.page)]);
    if (seq !== renderSeq || !requireAuth()) return;
    if (!r.ok) {
      shell.innerHTML = appLayout(`<div class="card">${emptyState('History unavailable', r.error || 'Try again.')}</div>`, 'history', 'Transaction history');
      return;
    }
    shell.innerHTML = appLayout(`
      ${pageHead('Ledger', 'Transaction history.', 'Every credit and debit from transactions.dat. Filters and paging run inside the C query function.')}
      <form class="filters" id="hist-form">
        <div class="field">
          <label for="h-type">Type</label>
          <select class="select" id="h-type">
            ${[['0', 'All types'], ['1', 'Withdrawal'], ['2', 'Deposit'], ['3', 'Transfer out'], ['4', 'Transfer in']]
              .map(([v, l]) => `<option value="${v}" ${f.type === v ? 'selected' : ''}>${l}</option>`).join('')}
          </select>
        </div>
        <div class="field"><label for="h-from">From date</label><input class="input" type="date" id="h-from" value="${esc(f.from)}"></div>
        <div class="field"><label for="h-to">To date</label><input class="input" type="date" id="h-to" value="${esc(f.to)}"></div>
        <div class="field"><label for="h-min">Min amount</label><input class="input input--mono" id="h-min" inputmode="numeric" placeholder="₹" value="${esc(f.min)}"></div>
        <div class="field"><label for="h-max">Max amount</label><input class="input input--mono" id="h-max" inputmode="numeric" placeholder="₹" value="${esc(f.max)}"></div>
        <button class="btn btn--sm" type="submit">Apply</button>
      </form>
      <div class="card" style="margin-top:18px">
        <div class="card-head">
          <h2>${r.total} record${r.total === 1 ? '' : 's'}</h2>
          <span class="mono small muted">Page ${r.page} of ${Math.max(1, r.pages)}</span>
        </div>
        ${ledgerTable(r.transactions)}
        <div class="pager">
          <span>Showing ${r.transactions.length} of ${r.total}</span>
          <div>
            <button class="btn btn--ghost btn--sm" id="h-prev" ${r.page <= 1 ? 'disabled' : ''}>Previous</button>
            <button class="btn btn--ghost btn--sm" id="h-next" ${r.page >= r.pages ? 'disabled' : ''}>Next</button>
          </div>
        </div>
      </div>
    `, 'history', 'Transaction history');

    document.getElementById('hist-form').addEventListener('submit', (e) => {
      e.preventDefault();
      historyState.filters = {
        type: document.getElementById('h-type').value,
        from: document.getElementById('h-from').value,
        to: document.getElementById('h-to').value,
        min: document.getElementById('h-min').value.trim(),
        max: document.getElementById('h-max').value.trim(),
      };
      historyState.page = 1;
      render();
    });
    const prev = document.getElementById('h-prev');
    const next = document.getElementById('h-next');
    if (prev) prev.addEventListener('click', () => { if (historyState.page > 1) { historyState.page--; render(); } });
    if (next) next.addEventListener('click', () => { if (historyState.page < r.pages) { historyState.page++; render(); } });
  }

  async function viewMini(seq) {
    if (!requireAuth()) return;
    shell.innerHTML = appLayout(`<div class="loading">Preparing the statement…</div>`, 'mini', 'Mini statement');
    const r = await api('MINI');
    if (seq !== renderSeq || !requireAuth()) return;
    if (!r.ok) { toast(r.error, 'err'); return; }
    const rows = r.transactions || [];
    shell.innerHTML = appLayout(`
      ${pageHead('Statement', 'Mini statement.', 'The ten most recent entries for this account, in statement form.')}
      <div class="card card--plain" style="padding:0;border:0;background:transparent">
        <div class="statement" id="mini-statement">
          <div class="statement-head">
            <div>
              <div class="mono-label">ATM SYSTEM · STATEMENT</div>
              <h2>${esc(r.name)}</h2>
              <div class="mono small muted">A/C ${esc(r.account.number)}</div>
            </div>
            <div class="mono">
              Generated<br>${esc(r.generated)}<br>
              Last 10 transactions
            </div>
          </div>
          <div class="mono" style="display:flex;justify-content:space-between;margin-bottom:12px">
            <span class="small muted">AVAILABLE BALANCE</span>
            <strong>${inr(r.account.balance)}</strong>
          </div>
          <table>
            <thead><tr><th>Date</th><th>Description</th><th>Amount</th><th>Balance</th></tr></thead>
            <tbody>
              ${rows.length ? rows.map((t) => `<tr>
                <td>${esc(t.date)}</td>
                <td>${esc(t.type)}</td>
                <td>${t.direction === 'credit' ? '+' : '−'} ${inr(t.amount)}</td>
                <td>${inr(t.balance)}</td>
              </tr>`).join('') : '<tr><td colspan="4" style="text-align:center;padding:26px 0" class="muted">No transactions yet. Use a service to create the first entry.</td></tr>'}
            </tbody>
          </table>
          <div class="statement-total">Closing balance: ${inr(r.account.balance)}</div>
          <div class="statement-foot">
            <span>Computer-generated statement · ATM SYSTEM</span>
            <span>Educational simulation · Not a bank document</span>
          </div>
        </div>
        <div class="receipt-actions" style="max-width:760px">
          <button class="btn" id="mini-print">Print / Save PDF</button>
          <button class="btn btn--ghost" id="mini-refresh">Refresh</button>
        </div>
      </div>
    `, 'mini', 'Mini statement');

    document.getElementById('mini-print').addEventListener('click', () => {
      printDoc(document.getElementById('mini-statement'), 'statement');
    });
    document.getElementById('mini-refresh').addEventListener('click', render);
  }

  async function viewSettings(seq) {
    if (!requireAuth()) return;
    shell.innerHTML = appLayout(`<div class="loading">Loading the account record…</div>`, 'settings', 'Account settings');
    const r = await api('PROFILE');
    if (seq !== renderSeq || !requireAuth()) return;
    if (!r.ok) {
      shell.innerHTML = appLayout(`<div class="card">${emptyState('Profile unavailable', r.error || 'Try again.')}</div>`, 'settings', 'Account settings');
      return;
    }
    const p = r.customer, a = r.account;
    shell.innerHTML = appLayout(`
      ${pageHead('Account', 'Settings and profile.', 'The details the C engine keeps for this account. Changes to the PIN are the only editable field.')}
      <div class="settings-grid">
        <div class="stack">
          <div class="card">
            <div class="card-head"><h2>Customer profile</h2><span class="chip chip--brass">${esc(p.id)}</span></div>
            ${kvRows([
              ['Full name', esc(p.name)],
              ['Date of birth', esc(p.dob)],
              ['Mobile', esc(p.mobile)],
              ['Email', esc(p.email)],
              ['Address', esc(p.address)],
              ['Customer since', esc(p.created_at)],
            ])}
          </div>
          <div class="card">
            <div class="card-head"><h2>Account information</h2><a href="#/balance">Balance</a></div>
            ${kvRows([
              ['Account number', esc(a.number)],
              ['Masked account', esc(a.masked)],
              ['Debit card', esc(a.card_masked)],
              ['Status', `<span class="chip ${a.status === 'Active' ? 'chip--ok' : 'chip--muted'}">${esc(a.status)}</span>`],
              ['Opened', esc(a.opened_at)],
              ['Last activity', esc(a.last_txn)],
            ])}
          </div>
        </div>
        <div class="stack">
          <div class="card">
            <div class="card-head"><h2>Security</h2></div>
            <p class="small muted">Your PIN is stored as a salted PBKDF2-HMAC-SHA256 digest. It is never returned by the engine.</p>
            <div class="form-actions" style="margin-top:18px">
              <a class="btn btn--ghost btn--sm" href="#/change-pin">Change ATM PIN</a>
            </div>
          </div>
          <div class="danger-zone">
            <h3>End this session</h3>
            <p>Signing out clears the engine session and the token held by this browser.</p>
            <button class="btn btn--danger btn--sm" data-logout type="button">Sign out</button>
          </div>
          <div class="card">
            <div class="card-head"><h2>Simulation notice</h2></div>
            <p class="small muted">This account exists only in local data files. Do not use real personal or banking details.</p>
          </div>
        </div>
      </div>
    `, 'settings', 'Account settings');
  }

  /* ---------------- router ---------------- */

  const VIEWS = {
    landing: viewLanding,
    register: viewRegister,
    login: viewLogin,
    about: viewAbout,
    dashboard: viewDashboard,
    balance: viewBalance,
    withdraw: viewWithdraw,
    deposit: viewDeposit,
    transfer: viewTransfer,
    'change-pin': viewChangePin,
    history: viewHistory,
    mini: viewMini,
    settings: viewSettings,
  };

  function currentRoute() {
    const raw = location.hash.replace(/^#\/?/, '').split('?')[0];
    return raw && VIEWS[raw] ? raw : 'landing';
  }

  function wireGlobal() {
    document.querySelectorAll('[data-logout]').forEach((btn) => {
      btn.addEventListener('click', logout);
    });
  }

  let renderSeq = 0;
  let booted = false;

  async function render() {
    if (!booted) return;
    const seq = ++renderSeq;
    const route = currentRoute();
    historyState.page = route === 'history' ? historyState.page : 1;
    const config = ROUTES[route] || ROUTES.landing;
    if (!config.public && !state.token) {
      go('#/login');
      return;
    }
    document.title = config.title + ' · ATM SYSTEM';
    const view = VIEWS[route];
    await view(seq);
    if (seq !== renderSeq) return;
    wireGlobal();
    if (route === 'history') { /* page number kept by handler */ }
    const viewEl = document.getElementById('view') || document.querySelector('.view');
    if (viewEl) viewEl.setAttribute('tabindex', '-1');
    window.scrollTo({ top: 0, behavior: 'instant' in window ? 'instant' : 'auto' });
  }

  window.addEventListener('hashchange', render);
  window.addEventListener('afterprint', () => {
    document.querySelectorAll('.printable').forEach((el) => {
      if (el.id !== 'shell') el.classList.remove('printable');
    });
  });

  async function boot() {
    if (state.token) {
      const r = await api('PROFILE');
      if (r.ok) { state.profile = r.customer; state.account = r.account; }
      else { clearSession(); }
    }
    booted = true;
    if (!location.hash) location.hash = '#/';
    render();
  }

  boot();
})();
