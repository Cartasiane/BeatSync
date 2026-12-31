// SPDX-License-Identifier: AGPL-3.0-or-later
// Adapted from AutoDigiEQ for BeatSync. Derived from digikit by Em D.
// https://github.com/ElekLabs/digikit
// The browser never edits a module. It chooses a complete SDK-built file.
const Device = ((packages) => {
  const sha = async (bytes) => new Uint8Array(await crypto.subtle.digest('SHA-256', bytes));
  const hex = (bytes) => Array.from(bytes, (b) => b.toString(16).padStart(2, '0')).join('');
  const equal = (a, b) => a.length === b.length && a.every((v, i) => b[i] === v);
  const requireValid = (ok) => {
    if (!ok) throw Error('BeatSync data failed validation. Refresh this page and try again.');
  };
  function header(bytes) {
    if (bytes.length < 160 || hex(bytes.subarray(0, 4)) !== '444b4d46') return;
    const v = new DataView(bytes.buffer, bytes.byteOffset, bytes.length);
    if (v.getUint32(4) !== 1 || v.getUint32(12) !== 160) return;
    const end = bytes.indexOf(0, 64);
    if (end < 65 || end >= 96) return;
    return {
      size: v.getUint32(8),
      runtime: v.getUint32(48),
      version: v.getUint32(52),
      role: v.getUint32(56),
      abi: v.getUint32(60),
      name: new TextDecoder().decode(bytes.subarray(64, end)),
    };
  }
  async function valid(bytes) {
    const h = header(bytes);
    if (!h || h.size !== bytes.length) return false;
    const copy = new Uint8Array(bytes);
    copy.fill(0, 16, 48);
    return equal(await sha(copy), bytes.subarray(16, 48));
  }
  async function build(profile) {
    requireValid(typeof profile === 'string' && Object.hasOwn(packages, profile));
    const entry = packages[profile];
    const bytes = Uint8Array.from(atob(entry.bytes), (c) => c.charCodeAt(0));
    const h = header(bytes);
    requireValid(
      h?.name === 'tak/beatsync' &&
        h.role === 0 &&
        h.runtime === 0x1103 &&
        h.version === 0x0802 &&
        h.size === entry.size &&
        (await valid(bytes)) &&
        hex(await sha(bytes)) === entry.sha256,
    );
    return bytes;
  }
  return { hex, sha, header, equal, valid, build };
})(typeof module === 'undefined' ? BeatSyncPackages : require('./profiles.js'));
if (typeof module !== 'undefined') module.exports = Device;
