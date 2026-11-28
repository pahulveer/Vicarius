(() => {
  const GH_USER = 'pahulveer';
  const REPO = 'Vicarius';
  const FALLBACK_URL = `https://github.com/${GH_USER}/${REPO}/releases/latest`;
  const API_URL = `https://api.github.com/repos/${GH_USER}/${REPO}/releases/latest`;

  // 1. Theme Persistence (Manga Paper <-> Neo-Manga Dark)
  const root = document.documentElement;
  const themeBtn = document.getElementById('themeToggle');
  const savedTheme = localStorage.getItem('vicarius_theme') || 'paper';

  function applyTheme(theme) {
    const next = theme === 'dark' ? 'dark' : 'paper';
    root.setAttribute('data-theme', next);
    localStorage.setItem('vicarius_theme', next);
    if (themeBtn) {
      themeBtn.textContent = next === 'dark' ? 'THEME: DARK' : 'THEME: PAPER';
    }
  }

  applyTheme(savedTheme);
  if (themeBtn) {
    themeBtn.addEventListener('click', () => {
      const current = root.getAttribute('data-theme');
      applyTheme(current === 'dark' ? 'paper' : 'dark');
    });
  }

  // 2. Showcase Tab Switching
  const tabPills = document.querySelectorAll('.tab-pill');
  const panes = document.querySelectorAll('.showcase-pane');
  tabPills.forEach((pill) => {
    pill.addEventListener('click', () => {
      const target = pill.getAttribute('data-tab');
      tabPills.forEach((p) => {
        const active = p === pill;
        p.classList.toggle('active', active);
        p.setAttribute('aria-selected', active ? 'true' : 'false');
      });
      panes.forEach((pane) => {
        pane.classList.toggle('active', pane.getAttribute('data-pane') === target);
      });
    });
  });

  // 3. Interactive SVG Stick Calibration Radar + 2.5D Joystick
  const radarSvg = document.getElementById('radarSvg');
  const radarVecLine = document.getElementById('radarVecLine');
  const radarDot = document.getElementById('radarDot');
  const joyShaft = document.getElementById('joyShaft');
  const joyKnob = document.getElementById('joyKnob');
  const coordX = document.getElementById('coordX');
  const coordY = document.getElementById('coordY');

  if (radarSvg && radarVecLine && radarDot && joyShaft && joyKnob && coordX && coordY) {
    const cx = 130;
    const cy = 120;
    const radius = 92;
    let targetX = 0;
    let targetY = 0;
    let curX = 0;
    let curY = 0;

    function updateTargetFromPointer(clientX, clientY) {
      const rect = radarSvg.getBoundingClientRect();
      const centerPxX = rect.left + rect.width * (cx / 260);
      const centerPxY = rect.top + rect.height * (cy / 260);
      const maxSpan = Math.max(80, Math.min(window.innerWidth, window.innerHeight) * 0.28);
      let nx = (clientX - centerPxX) / maxSpan;
      let ny = (clientY - centerPxY) / maxSpan;
      const mag = Math.hypot(nx, ny);
      if (mag > 1) {
        nx /= mag;
        ny /= mag;
      }
      targetX = nx;
      targetY = ny;
    }

    window.addEventListener('pointermove', (e) => {
      updateTargetFromPointer(e.clientX, e.clientY);
    }, { passive: true });

    window.addEventListener('pointerleave', () => {
      targetX = 0;
      targetY = 0;
    });

    function fmtCoord(v) {
      const clamped = Math.abs(v) < 0.005 ? 0 : v;
      return (clamped >= 0 ? '+' : '') + clamped.toFixed(2);
    }

    function animateRadar() {
      curX += (targetX - curX) * 0.18;
      curY += (targetY - curY) * 0.18;

      const px = cx + curX * radius;
      const py = cy + curY * radius;

      radarVecLine.setAttribute('x2', px.toFixed(2));
      radarVecLine.setAttribute('y2', py.toFixed(2));
      radarDot.setAttribute('cx', px.toFixed(2));
      radarDot.setAttribute('cy', py.toFixed(2));

      const knobX = 130 + curX * 16;
      const knobY = 220 + curY * 8;
      joyShaft.setAttribute('x2', knobX.toFixed(2));
      joyShaft.setAttribute('y2', knobY.toFixed(2));
      joyKnob.setAttribute('cx', knobX.toFixed(2));
      joyKnob.setAttribute('cy', knobY.toFixed(2));

      coordX.textContent = fmtCoord(curX);
      coordY.textContent = fmtCoord(curY);

      requestAnimationFrame(animateRadar);
    }

    requestAnimationFrame(animateRadar);
  }

  // 4. Live GitHub Releases API Fetch
  const releaseBadge = document.getElementById('releaseBadge');
  const downloadExeBtn = document.getElementById('downloadExeBtn');
  const downloadZipBtn = document.getElementById('downloadZipBtn');
  const exeSizeTag = document.getElementById('exeSizeTag');
  const zipSizeTag = document.getElementById('zipSizeTag');

  function formatMb(bytes) {
    if (!Number.isFinite(bytes) || bytes <= 0) return '';
    return `${(bytes / (1024 * 1024)).toFixed(2)} MB`;
  }

  async function hydrateLatestRelease() {
    try {
      const res = await fetch(API_URL, { headers: { Accept: 'application/vnd.github+json' } });
      if (!res.ok) throw new Error(`HTTP ${res.status}`);
      const release = await res.json();

      if (release.tag_name && releaseBadge) {
        releaseBadge.textContent = `LATEST RELEASE · ${release.tag_name}`;
      }

      const assets = Array.isArray(release.assets) ? release.assets : [];
      const exeAsset = assets.find((a) => typeof a.name === 'string' && a.name.toLowerCase().endsWith('.exe'));
      const zipAsset = assets.find((a) => typeof a.name === 'string' && a.name.toLowerCase().endsWith('.zip'));

      if (exeAsset && downloadExeBtn) {
        downloadExeBtn.href = exeAsset.browser_download_url || FALLBACK_URL;
        if (exeSizeTag && exeAsset.size) {
          exeSizeTag.textContent = formatMb(exeAsset.size);
        }
      }

      if (zipAsset && downloadZipBtn) {
        downloadZipBtn.href = zipAsset.browser_download_url || FALLBACK_URL;
        if (zipSizeTag && zipAsset.size) {
          zipSizeTag.textContent = formatMb(zipAsset.size);
        }
      }
    } catch {
      if (downloadExeBtn) downloadExeBtn.href = FALLBACK_URL;
      if (downloadZipBtn) downloadZipBtn.href = FALLBACK_URL;
    }
  }

  hydrateLatestRelease();
})();
