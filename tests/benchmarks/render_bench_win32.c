#include <stdio.h>
#include <windows.h>
#include <commctrl.h>
#include <LCUI.h>
#include <ptk.h>
#include <ui_server.h>
#include <ui/rect.h>
#include "render_bench.h"
#include "../scenes/spinner_perf_scene.h"

#define BENCH_FPS_INTERVAL_NS UINT64_C(1000000000)

typedef struct {
        bench_scene_t scene;
        spinner_perf_scene_t spinner;
        ptk_window_t *native;
        uint64_t fps_start;
        size_t fps_frames;
        bool closed;
} bench_window_t;

static LRESULT CALLBACK fixed_window_proc(HWND hwnd, UINT msg, WPARAM wparam,
                                          LPARAM lparam, UINT_PTR id,
                                          DWORD_PTR data)
{
        if (msg == WM_SYSCOMMAND) {
                /* Hiding the controls does not block a posted system command.
                 */
                switch (wparam & 0xFFF0) {
                case SC_SIZE:
                case SC_MAXIMIZE:
                        return 0;
                }
        } else if (msg == WM_NCDESTROY) {
                RemoveWindowSubclass(hwnd, fixed_window_proc, id);
        }
        return DefSubclassProc(hwnd, msg, wparam, lparam);
}

static bool fix_client_size(ptk_window_t *native, const bench_options_t *opt,
                            RECT *client)
{
        HWND hwnd = ptk_window_get_handle(native);
        DWORD style = (DWORD)GetWindowLongPtrW(hwnd, GWL_STYLE);
        DWORD ex_style = (DWORD)GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
        RECT outer = { 0 };

        if (!GetClientRect(hwnd, client)) {
                return false;
        }
        outer.right = opt->pixel_width ? opt->pixel_width : client->right;
        outer.bottom = opt->pixel_height ? opt->pixel_height : client->bottom;
        style &= ~(WS_MAXIMIZEBOX | WS_THICKFRAME);
        return AdjustWindowRectExForDpi(&outer, style, FALSE, ex_style,
                                        ptk_window_get_dpi(native)) &&
               SetWindowSubclass(hwnd, fixed_window_proc, 1, 0) &&
               SetWindowLongPtrW(hwnd, GWL_STYLE, style) != 0 &&
               SetWindowPos(hwnd, NULL, 0, 0, outer.right - outer.left,
                            outer.bottom - outer.top,
                            SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE |
                                SWP_FRAMECHANGED);
}

static void on_close(lcui_window_t *window, void *arg)
{
        bench_window_t *state = arg;

        state->closed = true;
}

static void build_spinner(bench_window_t *state)
{
        int i;

        spinner_perf_scene_build(&state->spinner);
        for (i = 0; i < state->spinner.count; ++i) {
                ui_spinner_set_running(state->spinner.spinners[i], false);
        }
        for (i = 0; i < SPINNER_PERF_BIG_COUNT; ++i) {
                ui_spinner_set_running(state->spinner.big[i], false);
        }
        state->scene.root = ui_root();
        state->scene.width = (int)SPINNER_PERF_BOX_W;
        state->scene.height = (int)SPINNER_PERF_BOX_H;
}

static void place_spinner(ui_widget_t *widget, float x, float y)
{
        ui_widget_set_style_string(widget, "position", "absolute");
        ui_widget_set_style_string(widget, "margin", "0");
        ui_widget_move(widget, x, y);
}

static void spread_spinner(spinner_perf_scene_t *scene, float width,
                           float height)
{
        int q, x, y, i, count, cols, rows, pass;
        int per_quadrant = scene->count / 4;
        float half_w = width / 2, half_h = height / 2;
        float big_x = width > 400 ? width - 400 : 0;
        float big_y = height > 400 ? height - 400 : 0;
        float dx, dy, ox, oy;
        ui_rect_t large[] = { { 0, 0, 400, 400 }, { big_x, big_y, 400, 400 } };

        ui_widget_resize(scene->box, width, height);
        ui_widget_resize(scene->content, width, height);
        place_spinner(scene->big[0], 0, 0);
        place_spinner(scene->big[1], big_x, big_y);
        for (q = 0; q < 4; ++q) {
                ox = q & 1 ? half_w : 0;
                oy = q & 2 ? half_h : 0;
                cols = (int)(half_w / 40);
                rows = (int)(half_h / 40);
                count = 0;
                i = 0;
                if (cols && rows) {
                        dx = half_w / cols;
                        dy = half_h / rows;
                        /* Count viable cells, then select evenly across them.
                         */
                        for (pass = 0; pass < 2; ++pass) {
                                int slot = 0;

                                if (pass && count < per_quadrant) {
                                        break;
                                }
                                for (y = 0; y < rows; ++y) {
                                        for (x = 0; x < cols; ++x) {
                                                ui_rect_t cell = {
                                                        ox + (x + 0.5f) * dx -
                                                            20,
                                                        oy + (y + 0.5f) * dy -
                                                            20,
                                                        40, 40
                                                };
                                                ui_rect_t overlap;

                                                if (ui_rect_overlap(&cell,
                                                                    &large[0],
                                                                    &overlap) ||
                                                    ui_rect_overlap(&cell,
                                                                    &large[1],
                                                                    &overlap)) {
                                                        continue;
                                                }
                                                if (!pass) {
                                                        ++count;
                                                } else if (
                                                    i < per_quadrant &&
                                                    slot++ ==
                                                        i * count /
                                                            per_quadrant) {
                                                        place_spinner(
                                                            scene->spinners
                                                                [q * per_quadrant +
                                                                 i++],
                                                            cell.x, cell.y);
                                                }
                                        }
                                }
                        }
                }
                for (i = 0; i < per_quadrant; ++i) {
                        if (count >= per_quadrant) {
                                break;
                        }
                        /* Compact clients cannot fit all 200 widgets without
                         * overlap. Keep their centers distributed. */
                        place_spinner(scene->spinners[q * per_quadrant + i],
                                      ox + (i % 10 + 0.5f) * half_w / 10 - 20,
                                      oy + (i / 10 + 0.5f) * half_h / 5 - 20);
                }
        }
}

static void count_quadrant(const bench_window_t *state, ui_widget_t *widget,
                           unsigned counts[4])
{
        float x, y;
        ui_widget_t *root = state->scene.root;

        ui_widget_get_offset(widget, root, &x, &y);
        x += widget->border_box.width / 2;
        y += widget->border_box.height / 2;
        if (x >= 0 && y >= 0 && x < root->content_box.width &&
            y < root->content_box.height) {
                ++counts[(x >= root->content_box.width / 2) +
                         2 * (y >= root->content_box.height / 2)];
        }
}

static void summarize_layout(const bench_window_t *state,
                             const bench_options_t *opt, bench_result_t *result)
{
        size_t i;

        if (opt->scene == BENCH_SPINNER) {
                for (i = 0; i < (size_t)state->spinner.count; ++i) {
                        count_quadrant(state, state->spinner.spinners[i],
                                       result->quadrant_tiles);
                }
                for (i = 0; i < SPINNER_PERF_BIG_COUNT; ++i) {
                        count_quadrant(state, state->spinner.big[i],
                                       result->quadrant_large);
                }
                return;
        }
        for (i = 0; i < BENCH_TILE_COLS * BENCH_TILE_ROWS; ++i) {
                count_quadrant(state, state->scene.grid[i],
                               result->quadrant_tiles);
        }
        if (opt->damage == BENCH_FRAGMENTED) {
                for (i = 0; i < 4; ++i) {
                        count_quadrant(state, state->scene.tiles[i],
                                       result->damage_quadrants);
                }
        }
}

static bool pump_frame(bench_window_t *state, const bench_result_t *result)
{
        ptk_process_native_events(PTK_PROCESS_EVENTS_ALL_IF_PRESENT);
        return !state->closed && ptk_window_is_visible(state->native) &&
               ptk_window_get_width(state->native) == result->pixel_width &&
               ptk_window_get_height(state->native) == result->pixel_height &&
               ptk_window_get_dpi(state->native) == result->dpi;
}

static bool render_frame(bench_window_t *state, const bench_options_t *opt,
                         bench_frame_t *frame)
{
        uint64_t start, updated, update_start, rendered, end;

        start = bench_now_ns();
        if (opt->scene == BENCH_SPINNER) {
                spinner_perf_scene_advance(&state->spinner, 37);
        } else if (!bench_scene_invalidate(&state->scene, opt->damage)) {
                return false;
        }
        update_start = bench_now_ns();
        lcui_ui_update();
        updated = bench_now_ns();
        frame->widgets = lcui_ui_render();
        rendered = bench_now_ns();
        ptk_window_present(state->native);
        end = bench_now_ns();
        frame->ns[BENCH_ADVANCE] = update_start - start;
        frame->ns[BENCH_UPDATE] = updated - update_start;
        frame->ns[BENCH_UI_SERVER] = rendered - updated;
        frame->ns[BENCH_PRESENT] = end - rendered;
        frame->ns[BENCH_TOTAL] = end - start;
        return (opt->scene == BENCH_SPINNER || opt->damage != BENCH_NONE) ==
               (frame->widgets > 0);
}

#ifdef LCUI_RENDER_BENCH_DIAG
static void collect_diagnostics(bench_result_t *result)
{
        size_t i;
        bench_render_diag_t render = bench_render_diag_snapshot();
        bench_present_diag_t present = bench_present_diag_snapshot();

        result->render_diag.input_rects += render.input_rects;
        result->render_diag.paint_rects += render.paint_rects;
        result->render_diag.paint_pixels += render.paint_pixels;
        result->render_diag.dirty_ticks += render.dirty_ticks;
        result->render_diag.paint_ticks += render.paint_ticks;
        result->present_diag.uploads += present.uploads;
        result->present_diag.upload_bytes += present.upload_bytes;
        result->present_diag.upload_ticks += present.upload_ticks;
        result->present_diag.blit_ticks += present.blit_ticks;
        for (i = 0; i < BENCH_HOT_COUNT; ++i) {
                result->hot_ticks[i] +=
                    InterlockedExchange64(&bench_hot_ticks[i], 0);
        }
        for (i = 0; i < BENCH_ROTATE_COUNT; ++i) {
                result->rotate_counts[i] +=
                    InterlockedExchange64(&bench_rotate_counts[i], 0);
        }
}
#endif

static void refresh_fps(bench_window_t *state, bench_result_t *result)
{
        char text[48];
        uint64_t now = bench_now_ns();
        uint64_t elapsed = now - state->fps_start;

        ++state->fps_frames;
        if (!elapsed ||
            (result->indicator_updates && elapsed < BENCH_FPS_INTERVAL_NS)) {
                return;
        }
        result->indicator_fps =
            (double)state->fps_frames * BENCH_FPS_INTERVAL_NS / elapsed;
        ++result->indicator_updates;
        state->fps_frames = 0;
        state->fps_start = now;
        snprintf(text, sizeof(text), "FPS %.1f", result->indicator_fps);
        ui_text_set_content(state->spinner.status, text);

        /* Flush the label as a separate frame, outside the timed work. */
        lcui_ui_update();
        lcui_ui_render();
        ptk_window_present(state->native);
}

static bool settle_window(bench_window_t *state)
{
        int i;

        for (i = 0; i < 8; ++i) {
                ptk_process_native_events(PTK_PROCESS_EVENTS_ALL_IF_PRESENT);
                if (state->closed) {
                        return false;
                }
                lcui_ui_update();
                lcui_ui_render();
                if (!ptk_window_is_visible(state->native)) {
                        continue;
                }
                ptk_window_present(state->native);
        }
        return ptk_window_is_visible(state->native);
}

int bench_run_window(const bench_options_t *opt, bench_result_t *result)
{
        size_t i;
        int status = 1;
        bench_window_t state = { 0 };
        bench_frame_t warmup;
        lcui_window_t *window;
        lcui_window_options_t options = { .title = L"LCUI render-bench" };
        RECT client;

        lcui_init();
        ptk_set_event_dispatcher(NULL);
        lcui_set_quit_on_last_window(false);
        ui_server_set_paint_flashing_enabled(false);
        if (opt->scene == BENCH_SPINNER) {
                build_spinner(&state);
        } else if (bench_scene_build(&state.scene, opt->scene)) {
                goto done;
        }
        options.width = state.scene.width;
        options.height = state.scene.height;
        window = lcui_window_create_for_widget(state.scene.root, &options);
        if (!window) {
                fputs("render-bench: could not create window\n", stderr);
                goto done;
        }
        state.native = lcui_window_get_handle(window);
        lcui_window_on_close(window, on_close, &state);
        if (!fix_client_size(state.native, opt, &client)) {
                fputs("render-bench: could not lock window size\n", stderr);
                goto done;
        }
        lcui_window_show(window);
        if (!settle_window(&state)) {
                fputs("render-bench: window did not become ready\n", stderr);
                goto done;
        }
        lcui_window_get_size(window, &result->logical_width,
                             &result->logical_height);
        result->pixel_width = ptk_window_get_width(state.native);
        result->pixel_height = ptk_window_get_height(state.native);
        result->dpi = ptk_window_get_dpi(state.native);
        if (!GetClientRect(ptk_window_get_handle(state.native), &client) ||
            client.right != result->pixel_width ||
            client.bottom != result->pixel_height ||
            (opt->pixel_width && (client.right != opt->pixel_width ||
                                  client.bottom != opt->pixel_height))) {
                fprintf(stderr,
                        "render-bench: could not establish client size (%dx%d "
                        "requested, %ldx%ld actual)\n",
                        opt->pixel_width, opt->pixel_height, client.right,
                        client.bottom);
                goto done;
        }
        if (opt->pixel_width) {
                float width = state.scene.root->content_box.width;
                float height = state.scene.root->content_box.height;

                if (opt->scene == BENCH_SPINNER) {
                        spread_spinner(&state.spinner, width, height);
                } else {
                        bench_scene_spread(&state.scene, width, height);
                }
                lcui_ui_update();
                lcui_ui_render();
                ptk_window_present(state.native);
                summarize_layout(&state, opt, result);
        }
        state.fps_start = bench_now_ns();
        for (i = 0; i < opt->warmup + opt->frames; ++i) {
                bench_frame_t *frame = i < opt->warmup
                                           ? &warmup
                                           : &result->frames[i - opt->warmup];

                if (!pump_frame(&state, result)) {
                        fputs("render-bench: window closed, hidden, resized or "
                              "changed DPI\n",
                              stderr);
                        goto done;
                }
#ifdef LCUI_RENDER_BENCH_DIAG
                if (i >= opt->warmup) {
                        bench_render_diag_reset();
                        bench_present_diag_reset();
                        for (int stage = 0; stage < BENCH_HOT_COUNT; ++stage) {
                                InterlockedExchange64(&bench_hot_ticks[stage],
                                                      0);
                        }
                        for (int stage = 0; stage < BENCH_ROTATE_COUNT;
                             ++stage) {
                                InterlockedExchange64(
                                    &bench_rotate_counts[stage], 0);
                        }
                }
#endif
                if (!render_frame(&state, opt, frame)) {
                        fputs("render-bench: unexpected window damage or paint "
                              "count\n",
                              stderr);
                        goto done;
                }
#ifdef LCUI_RENDER_BENCH_DIAG
                if (i >= opt->warmup) {
                        collect_diagnostics(result);
                }
#endif
                if (opt->scene == BENCH_SPINNER) {
                        refresh_fps(&state, result);
                }
        }
        status = 0;
done:
        lcui_destroy();
        return status;
}
