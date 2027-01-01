// The pads: every sound by name, to click or tap (nearer the bottom is
// harder, as on the kit's keyboard). The note number is the key that plays it.
const PADS = [
  ["Drums", [[36, "Kick"], [35, "Kick, open"], [38, "Snare"], [40, "Rimshot"], [37, "Side-stick"], [50, "Tom 1"], [48, "Tom 2"], [47, "Tom 3"], [45, "Tom 4"], [43, "Floor tom"], [41, "Big floor tom"]]],
  ["Cymbals", [[42, "Hat closed"], [22, "Hat loose"], [26, "Hat half open"], [46, "Hat open"], [44, "Hat foot"], [21, "Hat splash"], [51, "Ride"], [53, "Ride bell"], [59, "Ride edge"], [49, "Crash 1"], [57, "Crash 2"], [52, "China"], [55, "Stack"]]],
  ["Percussion", [[60, "Bongo high"], [61, "Bongo low"], [62, "Conga mute"], [63, "Conga open"], [64, "Tumba"], [65, "Timbale high"], [66, "Timbale low"], [56, "Cowbell"], [67, "Agogo high"], [68, "Agogo low"], [75, "Claves"], [76, "Block high"], [77, "Block low"], [54, "Tambourine"], [69, "Cabasa"], [70, "Maracas"], [73, "Guiro short"], [74, "Guiro long"], [78, "Cuica mute"], [79, "Cuica open"], [71, "Whistle short"], [72, "Whistle long"], [80, "Triangle mute"], [81, "Triangle open"], [58, "Vibraslap"], [39, "Claps"]]],
];

export function register(sk) {
  sk.widget("pads", (el, ctx) => {
    el.classList.add("pads");
    for (const [title, pads] of PADS) {
      const row = document.createElement("div");
      row.className = "pads-row";
      row.setAttribute("role", "group");
      row.setAttribute("aria-label", title);
      for (const [note, name] of pads) {
        const b = document.createElement("button");
        b.type = "button";
        b.className = "pad";
        b.dataset.note = note;
        const label = document.createElement("span"), key = document.createElement("small");
        label.textContent = name;
        key.textContent = note;
        b.append(label, key);
        const hit = (vel) => {
          ctx.noteOn(note, vel);
          b.classList.add("is-hit");
          setTimeout(() => { ctx.noteOff(note); b.classList.remove("is-hit"); }, 90);
        };
        b.addEventListener("pointerdown", (e) => {
          if (e.button) return;
          const r = b.getBoundingClientRect();
          hit(Math.round(45 + 80 * Math.min(1, Math.max(0, (e.clientY - r.top) / r.height))));
        });
        b.addEventListener("keydown", (e) => {
          if (e.repeat || (e.key !== "Enter" && e.key !== " ")) return;
          e.preventDefault();
          e.stopPropagation();   // Space would start the clock
          hit(100);
        });
        row.append(b);
      }
      el.append(row);
    }
  });
}
