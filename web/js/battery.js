// The phone's or tablet's own battery, where the browser says (Chrome on
// Android does; Safari doesn't). It stands in for the URC's battery.

let battery = null;
navigator.getBattery?.().then((b) => { battery = b; }, () => {});

// {level 0..1, charging}, or null if unknown.
export function deviceBattery() {
  return battery ? { level: battery.level, charging: battery.charging } : null;
}

// For the run screens' "Robot 11.8V   URC 4.02V" line: "URC 87%", or ''.
export function urcVolts() {
  const b = deviceBattery();
  return b ? `URC ${Math.round(b.level * 100)}%` : '';
}
