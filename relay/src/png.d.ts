/** wrangler.jsonc 의 rules: 그림은 바이트 그대로 들어온다 */
declare module "*.png" {
  const bytes: ArrayBuffer;
  export default bytes;
}
