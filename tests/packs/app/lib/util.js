export function check(cond, what) {
  if (!cond) throw new Error("pack test failed: " + what);
}
export const answer = 42;
