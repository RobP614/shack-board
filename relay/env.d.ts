// Worker bindings (mirrors [vars] in wrangler.toml).
declare namespace Cloudflare {
  interface Env {
    FW_REPO: string;
  }
}
