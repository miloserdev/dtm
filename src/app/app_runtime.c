#include "app_internal.h"

bool theme_resolve(App *a, const char *path, char *out, size_t cap) {
  if (!path || !*path) {
    out[0] = '\0';
    return false;
  }
  if (path[0] == '/') {
    snprintf(out, cap, "%s", path);
    return access(out, R_OK) == 0;
  }
  if (access(path, R_OK) == 0) {
    snprintf(out, cap, "%s", path);
    return true;
  }
  if (a->cfg->source_path[0]) {
    const char *slash = strrchr(a->cfg->source_path, '/');
    if (slash) {
      snprintf(out, cap, "%.*s/%s", (int)(slash - a->cfg->source_path),
               a->cfg->source_path, path);
      if (access(out, R_OK) == 0)
        return true;
    }
  }
  snprintf(out, cap, "configs/%s", path);
  return access(out, R_OK) == 0;
}

void app_load_themes(App *a) {
  char resolved[1024];
  char err[256] = {0};
  bool ok = false;

  if (theme_resolve(a, a->cfg->theme_dark_path, resolved, sizeof resolved))
    ok = dtm_theme_load_vscode(resolved, false, &a->theme_dark_saved, err,
                              sizeof err);
  if (!ok) {
    DTM_WARN("dark theme: %s", err[0] ? err : "file not found");
    dtm_theme_default_dark(&a->theme_dark_saved);
  }

  err[0] = '\0';
  ok = false;
  if (theme_resolve(a, a->cfg->theme_light_path, resolved, sizeof resolved))
    ok = dtm_theme_load_vscode(resolved, true, &a->theme_light_saved, err,
                              sizeof err);
  if (!ok) {
    DTM_WARN("light theme: %s", err[0] ? err : "file not found");
    dtm_theme_default_light(&a->theme_light_saved);
  }

  a->themes_loaded = true;
}

void app_set_theme(App *a, bool dark) {
  if (!a->themes_loaded)
    app_load_themes(a);
  a->dark_theme = dark;
  dtm_config_apply_theme(
      a->cfg, dark ? &a->theme_dark_saved : &a->theme_light_saved, dark);
  DTM_LOG("theme: %s", dark ? "dark" : "light");
  a->dirty = true;
}

bool app_fonts_load(App *a, char *err, size_t errsz) {
  DtmConfig *cfg = a->cfg;
  float scale = (a->be && a->be->scale > 0.0f) ? a->be->scale : 1.0f;
  int font_px = (int)lroundf((float)cfg->font_size * scale);
  int ui_px = (int)lroundf((float)cfg->ui_font_size * scale);
  if (font_px < 4)
    font_px = 4;
  if (ui_px < 4)
    ui_px = 4;

  DtmFont *term = dtm_font_create_ex(cfg->font_family, font_px, cfg->font_weight,
                                   cfg->line_height, err, errsz);
  if (!term)
    return false;
  DtmFont *ui =
      dtm_font_create_ex(cfg->ui_font_family, ui_px, cfg->ui_font_weight,
                        cfg->ui_font_line_height, err, errsz);
  if (!ui) {
    dtm_font_destroy(term);
    return false;
  }

  DtmFont *old_term = a->font;
  DtmFont *old_ui = a->ui_font;
  a->font = term;
  a->ui_font = ui;
  if (a->be) {
    a->be->font = term;
    if (a->be->font_changed)
      a->be->font_changed(a->be);
  }
  if (old_term)
    dtm_font_destroy(old_term);
  if (old_ui)
    dtm_font_destroy(old_ui);

  const DtmFontMetrics *m = dtm_font_metrics(term);
  const DtmFontMetrics *um = dtm_font_metrics(ui);
  a->cell_w = m->cell_w;
  a->cell_h = m->cell_h;
  a->ui_w = um->cell_w;
  a->ui_h = um->cell_h;
  DTM_LOG("font %s: cell=%dx%d baseline=%d px=%d weight=%d", cfg->font_family,
         m->cell_w, m->cell_h, m->baseline, m->px_size, cfg->font_weight);
  DTM_LOG("ui font %s: cell=%dx%d baseline=%d px=%d weight=%d",
         cfg->ui_font_family, um->cell_w, um->cell_h, um->baseline, um->px_size,
         cfg->ui_font_weight);
  a->dirty = true;
  return true;
}

