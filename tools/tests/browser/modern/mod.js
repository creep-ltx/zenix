// SPDX-License-Identifier: GPL-2.0-only
// spa.html's module: top-level await (ES2022) before its exports are ready.
export const answer = await Promise.resolve(42);
export let when = 'early';
await new Promise((r) => setTimeout(r, 10));
when = 'later';
