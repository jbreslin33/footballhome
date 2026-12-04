// frontend/js/game/input.js
//
// Taking over a player (James 12/03: "at least option to take them over" · "the human part is not
// a priority it just needs to be able to be done"). Restored from the pre-11/24 controls, off by
// default: the page is still a sim that just plays; only while you hold a player do these keys,
// the stick and the buttons do anything.
//
// A human replaces ONE thing in his player: the decision. What comes out is the same Intent the
// brain makes (core/Intent.hpp, PROTOCOL.md §4): a desire to move + a one-shot action. The server
// owns everything after it (his ratings, his body), and clamps whatever we send. [QUAKE]
//
// Keyboard: WASD / arrows move (camera-relative, client.js maps it); the action keys are ACTIONS
// below. Touch: drag anywhere on the lower 60% of the screen = a stick anchored where you touched;
// the action buttons are made by client.js from the same table.

(function () {
  'use strict';

  // PROTOCOL.md §4 action ids. key = the keyboard key; tier = its message_templates row (kind
  // game_play) for the button and the controls card.
  const ACTIONS = [
    { id: 1, key: ' ', tier: 'act_pass' },     // ground kick: the way you're pushing, else facing
    { id: 2, key: 'x', tier: 'act_loft' },
    { id: 4, key: 'q', tier: 'act_shoot' },
    { id: 5, key: 'f', tier: 'act_tackle' },
    { id: 6, key: 'e', tier: 'act_dive' },     // keepers only; the server ignores it for anyone else
  ];
  const MOVE_KEYS = ['w', 'a', 's', 'd', 'arrowup', 'arrowdown', 'arrowleft', 'arrowright'];

  class GameInput {
    constructor(joystickEl, knobEl) {
      this.enabled = false;
      this.keys = new Set();
      this.joy = { active: false, x: 0, y: 0 };
      this.joystickEl = joystickEl;
      this.knobEl = knobEl;
      this.pendingAction = 0;   // one-shot: the next intent carries it, then 0
      this.onRelease = null;    // Esc: give him back (client.js)

      window.addEventListener('keydown', (e) => {
        if (!this.enabled) return;
        const k = e.key.toLowerCase();
        if (k === 'escape') { if (this.onRelease) this.onRelease(); return; }
        const a = ACTIONS.find((x) => x.key === k);
        if (a || MOVE_KEYS.includes(k)) e.preventDefault();   // no page scroll, no camera keys
        if (a && !e.repeat) this.pendingAction = a.id;
        this.keys.add(k);
      });
      window.addEventListener('keyup', (e) => this.keys.delete(e.key.toLowerCase()));
      window.addEventListener('blur', () => this.keys.clear());   // a key held while the tab lost focus

      window.addEventListener('touchstart', (e) => this.touch(e), { passive: false });
      window.addEventListener('touchmove', (e) => this.touch(e), { passive: false });
      window.addEventListener('touchend', () => this.touchEnd());
      window.addEventListener('touchcancel', () => this.touchEnd());
    }

    setEnabled(on) {
      this.enabled = !!on;
      if (!on) { this.keys.clear(); this.touchEnd(); this.pendingAction = 0; }
    }

    // A button (touch or click) fires an action.
    fire(id) { if (this.enabled) this.pendingAction = id; }

    touch(e) {
      if (!this.enabled) return;
      const t = e.touches[0];
      if (!t) return;
      if (!this.joy.active) {
        // Lower 60% only, so the menu and taps up top still work.
        if (t.clientY < window.innerHeight * 0.4) return;
        if (e.target && e.target.closest && e.target.closest('button, select, input, #view-controls')) return;
        this.joy.active = true;
        this.joy.ox = t.clientX;
        this.joy.oy = t.clientY;
        this.joystickEl.style.display = 'block';
        this.joystickEl.style.left = (t.clientX - 60) + 'px';
        this.joystickEl.style.top = (t.clientY - 60) + 'px';
      }
      e.preventDefault();
      const R = 50;
      let dx = t.clientX - this.joy.ox, dy = t.clientY - this.joy.oy;
      const len = Math.hypot(dx, dy);
      if (len > R) { dx = dx / len * R; dy = dy / len * R; }
      this.knobEl.style.transform = `translate(${dx}px, ${dy}px)`;
      this.joy.x = dx / R;
      this.joy.y = dy / R;
    }

    touchEnd() {
      this.joy.active = false;
      this.joy.x = 0;
      this.joy.y = 0;
      if (this.joystickEl) this.joystickEl.style.display = 'none';
      if (this.knobEl) this.knobEl.style.transform = 'translate(0px, 0px)';
    }

    consumeAction() {
      const a = this.pendingAction;
      this.pendingAction = 0;
      return a;
    }

    // Desire in SCREEN space (x right, y down); client.js turns it into pitch space by the camera.
    vector() {
      let x = 0, y = 0;
      if (this.keys.has('w') || this.keys.has('arrowup')) y -= 1;
      if (this.keys.has('s') || this.keys.has('arrowdown')) y += 1;
      if (this.keys.has('a') || this.keys.has('arrowleft')) x -= 1;
      if (this.keys.has('d') || this.keys.has('arrowright')) x += 1;
      x += this.joy.x;
      y += this.joy.y;
      const len = Math.hypot(x, y);
      if (len > 1) { x /= len; y /= len; }
      return { x, y };
    }
  }

  GameInput.ACTIONS = ACTIONS;
  window.GameInput = GameInput;
})();
