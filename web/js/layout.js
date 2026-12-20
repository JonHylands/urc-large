// Room beside the URC's round screen for a side pane (the camera, camera.js).
// main.js's fit() asks sidePane(): with one, the window splits along its
// longer side, the screen in the first half and the pane, square, in the other.

let pane = null;
let onChange = () => {};

export function setSidePane(el) {
  pane = el;
  onChange();
}

export function sidePane() { return pane; }

export function onSidePaneChange(fn) { onChange = fn; }
