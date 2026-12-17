// Images: the robot photos (480 x 480, as on the URC) and the top-down Roz
// drawings (made at 3x by tools/make_roz_topdown.py --web). Each is
// {el, w, h, ready}: w and h are its size on the URC's screen, whatever its
// pixel size, so Painter.image() draws it sharp on a high-density screen.

import { Navigator } from './nav.js';
import { topdown, pose } from './roz_geom.js';

function load(src, w, h) {
  const img = { el: new Image(), w, h, ready: false };
  img.el.onload = () => {
    img.ready = true;
    Navigator.get().invalidate();
  };
  img.el.onerror = () => console.warn('image failed to load:', src);
  img.el.src = src;
  return img;
}

export const photos = {
  CRAWLER: load('img/crawler.jpg', 480, 480),
  PENDU: load('img/pendu.jpg', 480, 480),
  ROZ: load('img/roz.jpg', 480, 480),
  TTROBOT: load('img/ttrobot.jpg', 480, 480),
};

export const rozTopdown = load(topdown.src, topdown.w, topdown.h);
export const rozPoseCore = load(pose.core.src, pose.core.w, pose.core.h);
export const rozPoseHead = load(pose.head.src, pose.head.w, pose.head.h);
