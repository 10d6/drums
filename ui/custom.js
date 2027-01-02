// The pads: every sound by name, to click or tap (nearer the bottom is
// harder, as on the kit's keyboard). The note number is the key that plays it.
// Rolls and stirs last as long as the pad is held.
const HATS = [[42, "Hat closed"], [22, "Hat loose"], [26, "Hat half open"], [46, "Hat open"], [44, "Hat foot"], [21, "Hat splash"]];
const TOMS = [[50, "Tom 1"], [48, "Tom 2"], [47, "Tom 3"], [45, "Tom 4"], [43, "Floor tom"], [41, "Big floor tom"]];
// In the order of the Kit control: [drums, cymbals].
const KITS = [
  [[[36, "Kick"], [35, "Kick, open"], [38, "Snare"], [40, "Rimshot"], [37, "Side-stick"], ...TOMS],
    [...HATS, [51, "Ride"], [53, "Ride bell"], [59, "Ride edge"], [49, "Crash 1"], [57, "Crash 2"], [52, "China"], [55, "Stack"]]],
  [[[36, "Kick"], [35, "Kick + snares"], [38, "Snare"], [40, "Rimshot"], [37, "Cross-stick"], [24, "Buzz"], [25, "Roll", "hold"], [31, "Stick shot"], ...TOMS],
    [...HATS, [51, "Ride"], [53, "Ride bell"], [59, "Flat ride"], [49, "Crash"], [57, "Sizzle crash"], [52, "Low sizzle"], [55, "Small crash"]]],
  [[[36, "Kick"], [35, "Kick + snares"], [38, "Brush tap"], [39, "Brush slap"], [40, "Brush stir", "hold"], [24, "Brush edge"], [25, "Flutter", "hold"], [37, "Cross-stick"], [31, "Stick shot"], ...TOMS],
    [[42, "Hat closed"], [22, "Hat tight"], ...HATS.slice(2), [51, "Ride"], [53, "Ride bell"], [59, "Flat ride"], [49, "Crash"], [57, "Sizzle crash"], [52, "China"], [55, "Splash"]]],
  [[[36, "Cajon bass"], [29, "Cajon slap"], [30, "Cajon tone"], [35, "Kick"], [38, "Conga"], [24, "Conga mute"], [40, "Quinto"], [25, "Quinto mute"], [43, "Tumba"], [31, "Tumba mute"], [41, "Tumba low"], [50, "Bongo high"], [27, "High mute"], [48, "Bongo low"], [28, "Low mute"], [47, "Quinto low"], [45, "Conga low"]],
    [[42, "Shaker down"], [44, "Shaker up"], [22, "Maracas tap"], [21, "Maracas shake"], [37, "Clave"], [51, "Ride"], [53, "Cowbell, left"], [59, "Timbale tight"], [49, "Crash"], [57, "Sizzle crash"], [52, "China"], [55, "Splash"]]],
  [[[36, "Darbuka doum"], [38, "Darbuka tak"], [40, "Darbuka pa"], [37, "Darbuka rim"], [35, "Frame drum"], [29, "Frame mute"], [41, "Frame low"], [50, "Small frame high"], [48, "Small frame"], [47, "Small frame low"], [30, "Small mute"], [45, "Log drum high"], [43, "Log drum low"], [28, "Djembe, brush"], [24, "Cajon bass"], [25, "Cajon slap"], [27, "Cajon tone"],
    [82, "Tabla ghe"], [83, "Ghe short"], [84, "Ghe low"], [85, "Ke"], [86, "Na"], [87, "Na open"], [88, "Na soft"], [89, "Tun"], [90, "Tas"], [91, "Te"], [92, "Te muted"], [93, "Te ne"], [94, "Re"], [95, "Dhec"]],
    [[42, "Castanets"], [44, "Shaker down"], [26, "Shaker up"], [22, "Maracas shake"], [21, "Sleigh bells"], [51, "Finger cymbals"], [53, "Bell 1"], [59, "Bell 2"], [31, "Bell 3"], [49, "Gong"], [57, "Gong low"], [52, "China"], [55, "Splash"]]],
];
const PERCUSSION = [[60, "Bongo high"], [61, "Bongo low"], [62, "Conga mute"], [63, "Conga open"], [64, "Tumba"], [65, "Timbale high"], [66, "Timbale low"], [56, "Cowbell"], [67, "Agogo high"], [68, "Agogo low"], [75, "Claves"], [76, "Block high"], [77, "Block low"], [54, "Tambourine"], [69, "Cabasa"], [70, "Maracas"], [73, "Guiro short"], [74, "Guiro long"], [78, "Cuica mute"], [79, "Cuica open"], [71, "Whistle short"], [72, "Whistle long"], [80, "Triangle mute"], [81, "Triangle open"], [58, "Vibraslap"], [39, "Claps"]];

export function register(sk) {
  sk.widget("pads", (el, ctx) => {
    el.classList.add("pads");
    const rows = ["Drums", "Cymbals", "Percussion"].map((title) => {
      const row = document.createElement("div");
      row.className = "pads-row";
      row.setAttribute("role", "group");
      row.setAttribute("aria-label", title);
      el.append(row);
      return row;
    });
    const pad = ([note, name, hold]) => {
      const b = document.createElement("button");
      b.type = "button";
      b.className = "pad";
      b.dataset.note = note;
      const label = document.createElement("span"), key = document.createElement("small");
      label.textContent = name;
      key.textContent = hold ? note + " · hold" : note;
      b.append(label, key);
      let down = false;
      const press = (vel) => {
        if (down) return;
        down = true;
        ctx.noteOn(note, vel);
        b.classList.add("is-hit");
        if (!hold) setTimeout(lift, 90);
      };
      const lift = () => {
        if (!down) return;
        down = false;
        ctx.noteOff(note);
        b.classList.remove("is-hit");
      };
      b.addEventListener("pointerdown", (e) => {
        if (e.button) return;
        const r = b.getBoundingClientRect();
        if (hold) b.setPointerCapture(e.pointerId);
        press(Math.round(45 + 80 * Math.min(1, Math.max(0, (e.clientY - r.top) / r.height))));
      });
      for (const end of ["pointerup", "pointercancel", "lostpointercapture", "blur", "keyup"]) b.addEventListener(end, () => { if (hold) lift(); });
      b.addEventListener("contextmenu", (e) => { if (hold) e.preventDefault(); });   // a long touch
      b.addEventListener("keydown", (e) => {
        if (e.key !== "Enter" && e.key !== " ") return;
        e.preventDefault();
        e.stopPropagation();   // Space would start the clock
        if (!e.repeat) press(100);
      });
      b.lift = lift;
      return b;
    };
    const fill = (row, pads) => {
      for (const b of row.children) b.lift();
      row.replaceChildren(...pads.map(pad));
    };
    let shown = -1;
    ctx.onParam("kit", (v) => {
      const kit = Math.max(0, Math.min(KITS.length - 1, Math.round(v)));
      if (kit === shown) return;
      shown = kit;
      fill(rows[0], KITS[kit][0]);
      fill(rows[1], KITS[kit][1]);
      fill(rows[2], kit === 2 ? PERCUSSION.filter(([n]) => n !== 39) : PERCUSSION);   // 39 is the slap
    });
  });
}
