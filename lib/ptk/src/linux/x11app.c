/*
 * lib/ptk/src/linux/x11app.c
 *
 * Copyright (c) 2023-2026, Liu Chao <hello@lcui.dev> All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 *
 * This file is part of LCUI, distributed under the MIT License found
 * in the LICENSE.TXT file in the root directory of this source tree.
 */

#include <X11/Xutil.h>
#include <X11/Xos.h>
#include <X11/Xatom.h>
#include <X11/XKBlib.h>
#include <X11/cursorfont.h>
#include "ptk.h"
#include "x11app.h"

#if defined(PTK_LINUX) && defined(PTK_HAS_LIBX11)

#define MOUSE_WHEEL_DELTA 20
#define MIN_WINDOW_WIDTH 100
#define MIN_WINDOW_HEIGHT 40

#include <pandagl.h>

struct ptk_window {
        Window handle;
        int x, y;
        int width, height;
        int min_width, min_height;
        int max_width, max_height;

        /* calloc 零初始化即为 PTK_CURSOR_AUTO */
        ptk_cursor_type_t cursor;
        bool visible;
        bool maximized;

        GC gc;
        XImage *ximage;
        pd_canvas_t fb;

        /** list_t<pd_rect_t> */
        list_t rects;
        list_node_t node;
};

static struct ptk_x11app {
        int screen;
        Display *display;
        Window win_root;
        Window win_events;
        Atom wm_delete;
        Atom wm_exit;
        Atom net_wm_icon;
        Colormap cmap;

        /* 按 ptk_cursor_type_t 索引的惰性光标缓存，None(0) 表示未创建 */
        Cursor cursor_shapes[PTK_CURSOR_TOTAL];

        int exit_code;

        /** list_t<ptk_native_event_listener_t> */
        list_t native_listeners;

        /** list_t<ptk_window_t> */
        list_t windows;
} x11_app;

static void ptk_x11window__show(ptk_window_t *wnd);
static void ptk_x11window__set_size(ptk_window_t *wnd, int width, int height);

static bool ptk_x11window__update_position(ptk_window_t *wnd, int *x, int *y)
{
        Window child, root;
        int actual_x = wnd ? wnd->x : 0;
        int actual_y = wnd ? wnd->y : 0;

        if (!wnd) {
                return false;
        }
        root = DefaultRootWindow(x11_app.display);
        if (!XTranslateCoordinates(x11_app.display, wnd->handle, root, 0, 0,
                                   &actual_x, &actual_y, &child)) {
                return false;
        }
        wnd->x = actual_x;
        wnd->y = actual_y;
        if (x) {
                *x = actual_x;
        }
        if (y) {
                *y = actual_y;
        }
        return true;
}

static bool ptk_x11window__is_maximized(ptk_window_t *wnd)
{
        Atom actual_type;
        Atom wm_state;
        Atom max_horz;
        Atom max_vert;
        int actual_format;
        unsigned long i, nitems, bytes_after;
        unsigned char *data = NULL;
        bool maximized = false;

        if (!wnd) {
                return false;
        }
        wm_state = XInternAtom(x11_app.display, "_NET_WM_STATE", False);
        max_horz =
            XInternAtom(x11_app.display, "_NET_WM_STATE_MAXIMIZED_HORZ", False);
        max_vert =
            XInternAtom(x11_app.display, "_NET_WM_STATE_MAXIMIZED_VERT", False);
        if (XGetWindowProperty(x11_app.display, wnd->handle, wm_state, 0, 32,
                               False, XA_ATOM, &actual_type, &actual_format,
                               &nitems, &bytes_after, &data) == Success &&
            actual_type == XA_ATOM && actual_format == 32 && data) {
                Atom *atoms = (Atom *)data;
                bool has_horz = false;
                bool has_vert = false;

                for (i = 0; i < nitems; ++i) {
                        if (atoms[i] == max_horz) {
                                has_horz = true;
                        } else if (atoms[i] == max_vert) {
                                has_vert = true;
                        }
                }
                maximized = has_horz && has_vert;
        }
        if (data) {
                XFree(data);
        }
        return maximized;
}

static bool ptk_x11window__is_visible(ptk_window_t *wnd)
{
        return wnd && wnd->visible;
}

static void ptk_x11window__apply_maximized(ptk_window_t *wnd)
{
        Atom max_horz;
        Atom max_vert;
        Atom wm_state;
        Window root;
        XEvent event = { 0 };

        root = DefaultRootWindow(x11_app.display);
        wm_state = XInternAtom(x11_app.display, "_NET_WM_STATE", False);
        max_horz =
            XInternAtom(x11_app.display, "_NET_WM_STATE_MAXIMIZED_HORZ", False);
        max_vert =
            XInternAtom(x11_app.display, "_NET_WM_STATE_MAXIMIZED_VERT", False);
        event.xclient.type = ClientMessage;
        event.xclient.window = wnd->handle;
        event.xclient.message_type = wm_state;
        event.xclient.format = 32;
        event.xclient.data.l[0] = wnd->maximized ? 1 : 0;
        event.xclient.data.l[1] = max_horz;
        event.xclient.data.l[2] = max_vert;
        event.xclient.data.l[3] = 1;
        XSendEvent(x11_app.display, root, False,
                   SubstructureNotifyMask | SubstructureRedirectMask, &event);
        XFlush(x11_app.display);
}

static void ptk_x11window__set_maximized(ptk_window_t *wnd, bool maximized)
{
        if (!wnd) {
                return;
        }
        wnd->maximized = maximized;
        if (!wnd->visible) {
                return;
        }
        ptk_x11window__apply_maximized(wnd);
}

static int convert_keycode(KeySym keysym)
{
        switch (keysym) {
        case XK_Tab:
                return KEY_TAB;
        case XK_Escape:
                return KEY_ESCAPE;
        case XK_Return:
                return KEY_ENTER;
        case XK_Delete:
                return KEY_DELETE;
        case XK_BackSpace:
                return KEY_BACKSPACE;
        case XK_Home:
                return KEY_HOME;
        case XK_Left:
                return KEY_LEFT;
        case XK_Up:
                return KEY_UP;
        case XK_Right:
                return KEY_RIGHT;
        case XK_Down:
                return KEY_DOWN;
        case XK_Page_Up:
                return KEY_PAGEUP;
        case XK_Page_Down:
                return KEY_PAGEDOWN;
        case XK_End:
                return KEY_END;
        case XK_Control_R:
        case XK_Control_L:
                return KEY_CONTROL;
        case XK_Shift_R:
        case XK_Shift_L:
                return KEY_SHIFT;
        case XK_Alt_L:
        case XK_Alt_R:
                return KEY_ALT;
        case XK_Caps_Lock:
                return KEY_CAPITAL;
        case XK_comma:
                return KEY_COMMA;
        case XK_period:
                return KEY_PERIOD;
        case XK_minus:
                return KEY_MINUS;
        case XK_slash:
                return KEY_SLASH;
        case XK_semicolon:
                return KEY_SEMICOLON;
        case XK_equal:
                return KEY_EQUAL;
        case XK_bracketleft:
                return KEY_BRACKETLEFT;
        case XK_bracketright:
                return KEY_BRACKETRIGHT;
        case XK_backslash:
                return KEY_BACKSLASH;
        case XK_apostrophe:
                return KEY_APOSTROPHE;
        case XK_grave:
                return KEY_GRAVE;
        default:
                break;
        }
        return keysym;
}

static ptk_window_t *ptk_x11window__create(const wchar_t *title, int x, int y,
                                           int width, int height,
                                           ptk_window_t *parent)
{
        ptk_window_t *wnd;
        unsigned long bdcolor = BlackPixel(x11_app.display, x11_app.screen);
        unsigned long bgcolor = WhitePixel(x11_app.display, x11_app.screen);

        wnd = calloc(sizeof(ptk_window_t), 1);
        wnd->gc = NULL;
        wnd->ximage = NULL;
        wnd->node.data = wnd;
        wnd->width = width;
        wnd->height = height;
        wnd->x = x;
        wnd->y = y;
        pd_canvas_init(&wnd->fb);
        list_create(&wnd->rects);
        wnd->fb.color_type = PD_COLOR_TYPE_ARGB;
        wnd->handle = XCreateSimpleWindow(x11_app.display, x11_app.win_root, x,
                                          y, y_max(width, MIN_WINDOW_WIDTH),
                                          y_max(height, MIN_WINDOW_HEIGHT), 1,
                                          bdcolor, bgcolor);
        list_append_node(&x11_app.windows, &wnd->node);
        return wnd;
}

static void ptk_x11window__on_destroy(ptk_window_t *wnd)
{
        list_unlink(&x11_app.windows, &wnd->node);
        list_destroy(&wnd->rects, free);
        if (wnd->ximage) {
                XDestroyImage(wnd->ximage);
                wnd->ximage = NULL;
        }
        if (wnd->gc) {
                XFreeGC(x11_app.display, wnd->gc);
                wnd->gc = NULL;
        }
        free(wnd);
}

static ptk_window_t *ptk_x11app_get_window_by_handle(void *handle)
{
        list_node_t *node;

        for (list_each(node, &x11_app.windows)) {
                if (((ptk_window_t *)node->data)->handle == *(Window *)handle) {
                        return node->data;
                }
        }
        return NULL;
}

static void ptk_x11window__on_size(ptk_window_t *wnd, int width, int height)
{
        int depth;
        XGCValues gcv;
        Visual *visual;

        width = y_max(MIN_WINDOW_WIDTH, width);
        height = y_max(MIN_WINDOW_HEIGHT, height);
        if (width == wnd->width && height == wnd->height && wnd->ximage &&
            wnd->gc) {
                return;
        }
        if (wnd->ximage) {
                XDestroyImage(wnd->ximage);
                wnd->ximage = NULL;
        }
        if (wnd->gc) {
                XFreeGC(x11_app.display, wnd->gc);
                wnd->gc = NULL;
        }
        pd_canvas_init(&wnd->fb);
        wnd->width = width;
        wnd->height = height;
        depth = DefaultDepth(x11_app.display, x11_app.screen);
        switch (depth) {
        case 32:
        case 24:
                wnd->fb.color_type = PD_COLOR_TYPE_ARGB;
                break;
        default:
                logger_error("[x11_app] unsupport depth: %d.\n", depth);
                break;
        }
        pd_canvas_create(&wnd->fb, width, height);
        visual = DefaultVisual(x11_app.display, x11_app.screen);
        wnd->ximage =
            XCreateImage(x11_app.display, visual, depth, ZPixmap, 0,
                         (char *)(wnd->fb.bytes), width, height, 32, 0);
        if (!wnd->ximage) {
                pd_canvas_destroy(&wnd->fb);
                logger_error("[x11_app] create XImage faild.\n");
                return;
        }
        gcv.graphics_exposures = False;
        wnd->gc =
            XCreateGC(x11_app.display, wnd->handle, GCGraphicsExposures, &gcv);
        if (!wnd->gc) {
                logger_error("[x11_app] create graphics context faild.\n");
        }
}

static int x11_ptk_process_native_event(void)
{
        KeySym keysym;
        Display *dsp = x11_app.display;
        XEvent xe = { 0 };

        list_node_t *node;
        ptk_native_event_listener_t *listener;
        ptk_event_t e = { 0 };

        XNextEvent(x11_app.display, &xe);
        e.window = ptk_x11app_get_window_by_handle(&xe.xany.window);
        switch (xe.type) {
        case ConfigureNotify:
                if (!e.window) {
                        break;
                }
                ptk_x11window__update_position(e.window, NULL, NULL);
                e.type = PTK_EVENT_MOVE;
                ptk_process_event(&e);
                e.type = PTK_EVENT_SIZE;
                e.size.width = xe.xconfigure.width;
                e.size.height = xe.xconfigure.height;
                ptk_x11window__on_size(e.window, xe.xconfigure.width,
                                       xe.xconfigure.height);
                ptk_process_event(&e);
                break;
        case Expose:
                e.type = PTK_EVENT_PAINT;
                e.paint.rect.x = xe.xexpose.x;
                e.paint.rect.y = xe.xexpose.y;
                e.paint.rect.width = xe.xexpose.width;
                e.paint.rect.height = xe.xexpose.height;
                ptk_process_event(&e);
                break;
        case KeyPress:
        case KeyRelease: {
                int min_keycode, max_keycode;

                e.type =
                    xe.type == KeyPress ? PTK_EVENT_KEYDOWN : PTK_EVENT_KEYUP;
                XAutoRepeatOn(dsp);
                keysym = XkbKeycodeToKeysym(dsp, xe.xkey.keycode, 0, 1);
                e.key.code = convert_keycode(keysym);
                e.key.shift_key = xe.xkey.state & ShiftMask ? true : false;
                e.key.ctrl_key = xe.xkey.state & ControlMask ? true : false;
                // @WhoAteDaCake
                // TODO: this triggers and line 155 causes event to trigger
                // twice? I tried to remove the one in if statement and put it
                // to the end of the function but it doesn't seem to work
                // properly then? Needs investigation
                ptk_process_event(&e);
                XDisplayKeycodes(dsp, &min_keycode, &max_keycode);
                if (keysym >= min_keycode && keysym <= max_keycode &&
                    e.type == PTK_EVENT_KEYDOWN && !e.key.ctrl_key) {
                        e.type = PTK_EVENT_KEYPRESS;
                        e.key.code = XkbKeycodeToKeysym(
                            dsp, xe.xkey.keycode, 0,
                            xe.xkey.state & ShiftMask ? 1 : 0);
                        ptk_process_event(&e);
                }
                break;
        }
        case FocusIn:
                e.type = PTK_EVENT_FOCUS;
                ptk_process_event(&e);
                break;
        case FocusOut:
                e.type = PTK_EVENT_UNFOCUS;
                ptk_process_event(&e);
                break;
        case MotionNotify:
                e.type = PTK_EVENT_MOUSEMOVE;
                e.mouse.x = xe.xmotion.x;
                e.mouse.y = xe.xmotion.y;
                ptk_process_event(&e);
                break;
        case ButtonPress:
                if (xe.xbutton.button == Button4) {
                        e.type = PTK_EVENT_WHEEL;
                        e.wheel.delta_y = MOUSE_WHEEL_DELTA;
                } else if (xe.xbutton.button == Button5) {
                        e.type = PTK_EVENT_WHEEL;
                        e.wheel.delta_y = -MOUSE_WHEEL_DELTA;
                } else {
                        e.type = PTK_EVENT_MOUSEDOWN;
                        e.mouse.x = xe.xbutton.x;
                        e.mouse.y = xe.xbutton.y;
                        e.mouse.button = xe.xbutton.button;
                }
                ptk_process_event(&e);
                break;
        case ButtonRelease:
                e.type = PTK_EVENT_MOUSEUP;
                e.mouse.x = xe.xbutton.x;
                e.mouse.y = xe.xbutton.y;
                e.mouse.button = xe.xbutton.button;
                ptk_process_event(&e);
                break;
        /**
         * FIXME: 调用 XDestroyWindow() 后未接收到 DestroyNotify 事件
         */
        // case DestroyNotify:
        case ClientMessage:
                if (xe.xclient.data.l[0] == x11_app.wm_delete) {
                        logger_debug("WM_DELETE_WINNDOW\n");
                        e.type = PTK_EVENT_CLOSE;
                        ptk_process_event(&e);
                        ptk_x11window__on_destroy(e.window);
                } else if (xe.xclient.data.l[0] == x11_app.wm_exit) {
                        logger_debug("WM_EXIT\n");
                        e.type = PTK_EVENT_QUIT;
                        ptk_process_event(&e);
                        return 0;
                }
                break;
        default:
                break;
        }
        ptk_event_destroy(&e);
        for (list_each(node, &x11_app.native_listeners)) {
                listener = node->data;
                if (listener->type == xe.type) {
                        listener->handler(&xe, listener->data);
                }
        }
        return 1;
}

static int ptk_x11app_pending(void)
{
        XFlush(x11_app.display);
        return XEventsQueued(x11_app.display, QueuedAlready);
}

static int x11_ptk_process_native_events(ptk_process_events_option_t option)
{
        int ret = 0;

        x11_app.exit_code = 0;
        if (option == PTK_PROCESS_EVENTS_ONE_IF_PRESENT ||
            option == PTK_PROCESS_EVENTS_ALL_IF_PRESENT) {
                do {
                        ptk_tick();
                        if (!ptk_x11app_pending()) {
                                break;
                        }
                        x11_ptk_process_native_event();
                        ptk_process_events();
                } while (option == PTK_PROCESS_EVENTS_ALL_IF_PRESENT);
                return x11_app.exit_code;
        }
        do {
                for (ptk_tick(); !ptk_x11app_pending(); ptk_tick()) {
                        ptk_process_events();
                        y_sleep(1);
                }
                ret = x11_ptk_process_native_event();
                ptk_process_events();
        } while (option == PTK_PROCESS_EVENTS_UNTIL_QUIT && ret != 0);
        return x11_app.exit_code;
}

static int x11_ptk_add_native_event_listener(int type,
                                             ptk_native_event_handler_t handler,
                                             void *data)
{
        ptk_native_event_listener_t *listener;

        listener = malloc(sizeof(ptk_native_event_listener_t));
        if (!listener) {
                return -1;
        }
        listener->handler = handler;
        listener->data = data;
        listener->type = type;
        list_append(&x11_app.native_listeners, listener);
        return 0;
}

static int x11_ptk_remove_native_event_listener(
    int type, ptk_native_event_handler_t handler)
{
        list_node_t *node, *prev;
        ptk_native_event_listener_t *listener;

        for (list_each(node, &x11_app.native_listeners)) {
                prev = node->prev;
                listener = node->data;
                if (listener->handler == handler && listener->type == type) {
                        list_delete_node(&x11_app.native_listeners, node);
                        free(listener);
                        node = prev;
                        return 0;
                }
        }
        return -1;
}

static int x11_ptk_screen_get_width(void)
{
        Screen *s = DefaultScreenOfDisplay(x11_app.display);
        return XWidthOfScreen(s);
}

static int x11_ptk_screen_get_height(void)
{
        Screen *s = DefaultScreenOfDisplay(x11_app.display);
        return XHeightOfScreen(s);
}

static void ptk_x11window__activate(ptk_window_t *wnd)
{
        XSetWMProtocols(x11_app.display, wnd->handle, &x11_app.wm_delete, 1);
        XSelectInput(x11_app.display, wnd->handle,
                     ExposureMask | KeyPressMask | ButtonPress |
                         StructureNotifyMask | ButtonReleaseMask |
                         KeyReleaseMask | EnterWindowMask | LeaveWindowMask |
                         PointerMotionMask | Button1MotionMask |
                         VisibilityChangeMask);
        XFlush(x11_app.display);
        ptk_x11window__show(wnd);
}

static void ptk_x11window__close(ptk_window_t *wnd)
{
        ptk_event_t e = { 0 };

        // A hidden or unmapped window has no window manager to deliver
        // WM_DELETE_WINDOW, so emit the same close event and destroy the
        // platform window directly. This also keeps programmatic close()
        // deterministic on X11.
        e.type = PTK_EVENT_CLOSE;
        e.window = wnd;
        ptk_process_event(&e);
        ptk_x11window__on_destroy(wnd);
}

static void ptk_x11window__destroy(ptk_window_t *wnd)
{
        XDestroyWindow(x11_app.display, wnd->handle);
}

static void ptk_x11window__set_title(ptk_window_t *wnd, const wchar_t *title)
{
        size_t len;
        char *utf8_title;
        XTextProperty name;

        len = encode_utf8(NULL, title, 0) + 1;
        utf8_title = malloc(sizeof(char) * len);
        if (!title) {
                return;
        }
        len = encode_utf8(utf8_title, title, len);
        name.value = (unsigned char *)utf8_title;
        name.encoding = XA_STRING;
        name.format = 8 * sizeof(char);
        name.nitems = len;
        XSetWMName(x11_app.display, wnd->handle, &name);
        free(utf8_title);
}

static void ptk_x11window__set_icons(ptk_window_t *wnd,
                                     const ptk_icon_image_t *images, int count)
{
        int i, x, y;
        size_t pos = 0;
        size_t size = 0;
        unsigned long *data;

        if (!wnd || !wnd->handle) {
                return;
        }
        if (count <= 0 || !images) {
                XDeleteProperty(x11_app.display, wnd->handle,
                                x11_app.net_wm_icon);
                return;
        }
        for (i = 0; i < count; ++i) {
                if (images[i].width <= 0 || images[i].height <= 0 ||
                    !images[i].argb) {
                        continue;
                }
                size += 2 + (size_t)images[i].width * images[i].height;
        }
        if (size == 0) {
                XDeleteProperty(x11_app.display, wnd->handle,
                                x11_app.net_wm_icon);
                return;
        }
        data = malloc(size * sizeof(unsigned long));
        if (!data) {
                return;
        }
        for (i = 0; i < count; ++i) {
                if (images[i].width <= 0 || images[i].height <= 0 ||
                    !images[i].argb) {
                        continue;
                }
                data[pos++] = (unsigned long)images[i].width;
                data[pos++] = (unsigned long)images[i].height;
                for (y = 0; y < images[i].height; ++y) {
                        for (x = 0; x < images[i].width; ++x) {
                                data[pos++] =
                                    images[i].argb[y * images[i].width + x];
                        }
                }
        }
        XChangeProperty(x11_app.display, wnd->handle, x11_app.net_wm_icon,
                        XA_CARDINAL, 32, PropModeReplace, (unsigned char *)data,
                        (int)pos);
        free(data);
}

static void ptk_x11window__set_size(ptk_window_t *wnd, int width, int height)
{
        // Ignore useless events and avoid infinite window size changes
        if (wnd->width == width && wnd->height == height) {
                return;
        }
        // Keep the cached client size in sync immediately: the ConfigureNotify
        // event from XResizeWindow() is asynchronous, so callers that query the
        // size right after set_size() must not observe the previous value.
        wnd->width = width;
        wnd->height = height;
        XResizeWindow(x11_app.display, wnd->handle, width, height);
        // When XResizeWindow() is called, the x and y values in the
        // ConfigureNotify event sent by XResizeWindow() are old because the
        // position set by the previous call to XMoveWindow() has not been
        // updated. Therefore, we need to set the latest position again.
        XMoveWindow(x11_app.display, wnd->handle, wnd->x, wnd->y);
        // X11 does not deliver ConfigureNotify for resizes of an unmapped
        // window, so update the backing store and notify the UI immediately.
        ptk_x11window__on_size(wnd, wnd->width, wnd->height);
        {
                ptk_event_t e = { 0 };
                e.type = PTK_EVENT_SIZE;
                e.window = wnd;
                e.size.width = wnd->width;
                e.size.height = wnd->height;
                ptk_process_event(&e);
        }
}

static void ptk_x11window__set_position(ptk_window_t *wnd, int x, int y)
{
        if (wnd->x == x && wnd->y == y) {
                return;
        }
        wnd->x = x;
        wnd->y = y;
        XMoveWindow(x11_app.display, wnd->handle, x, y);
}

static void ptk_x11window__get_position(ptk_window_t *wnd, int *x, int *y)
{
        // Return the cached position. ConfigureNotify events keep it in sync
        // with the window manager, while XTranslateCoordinates() on a hidden
        // or freshly created window can report an unmapped/border position.
        if (x) {
                *x = wnd ? wnd->x : 0;
        }
        if (y) {
                *y = wnd ? wnd->y : 0;
        }
}

static void *ptk_x11window__get_handle(ptk_window_t *wnd)
{
        return &wnd->handle;
}

static int ptk_x11window__get_width(ptk_window_t *wnd)
{
        return wnd->width;
}

static int ptk_x11window__get_height(ptk_window_t *wnd)
{
        return wnd->height;
}

static void ptk_x11window__set_min_width(ptk_window_t *wnd, int min_width)
{
        wnd->min_width = min_width;
}

static void ptk_x11window__set_min_height(ptk_window_t *wnd, int min_height)
{
        wnd->min_height = min_height;
}

static void ptk_x11window__set_max_width(ptk_window_t *wnd, int max_width)
{
        wnd->max_width = max_width;
}

static void ptk_x11window__set_max_height(ptk_window_t *wnd, int max_height)
{
        wnd->max_height = max_height;
}

/* 取（并按需创建、缓存）类型对应的系统光标资源 */
static Cursor ptk_x11window__get_shape(ptk_cursor_type_t type)
{
        unsigned glyph;
        XColor black = { 0 };
        Pixmap pixmap;

        if (type >= PTK_CURSOR_TOTAL) {
                type = PTK_CURSOR_AUTO;
        }
        if (x11_app.cursor_shapes[type] != None) {
                return x11_app.cursor_shapes[type];
        }
        if (type == PTK_CURSOR_NONE) {
                /* 1x1 全空掩码 pixmap：指针进入窗口时不可见 */
                pixmap =
                    XCreatePixmap(x11_app.display, x11_app.win_root, 1, 1, 1);
                x11_app.cursor_shapes[type] = XCreatePixmapCursor(
                    x11_app.display, pixmap, pixmap, &black, &black, 0, 0);
                XFreePixmap(x11_app.display, pixmap);
                return x11_app.cursor_shapes[type];
        }
        switch (type) {
        case PTK_CURSOR_HELP:
                glyph = XC_question_arrow;
                break;
        case PTK_CURSOR_POINTER:
        case PTK_CURSOR_GRABBING:
                glyph = XC_hand2;
                break;
        case PTK_CURSOR_GRAB:
                glyph = XC_hand1;
                break;
        case PTK_CURSOR_PROGRESS:
        case PTK_CURSOR_WAIT:
                glyph = XC_watch;
                break;
        case PTK_CURSOR_CELL:
                glyph = XC_cross;
                break;
        case PTK_CURSOR_CROSSHAIR:
                glyph = XC_crosshair;
                break;
        case PTK_CURSOR_TEXT:
        case PTK_CURSOR_VERTICAL_TEXT:
                glyph = XC_xterm;
                break;
        case PTK_CURSOR_MOVE:
        case PTK_CURSOR_ALL_SCROLL:
                glyph = XC_fleur;
                break;
        case PTK_CURSOR_NO_DROP:
        case PTK_CURSOR_NOT_ALLOWED:
                glyph = XC_circle;
                break;
        case PTK_CURSOR_COPY:
                glyph = XC_plus;
                break;
        case PTK_CURSOR_COL_RESIZE:
        case PTK_CURSOR_EW_RESIZE:
        case PTK_CURSOR_E_RESIZE:
        case PTK_CURSOR_W_RESIZE:
                glyph = XC_sb_h_double_arrow;
                break;
        case PTK_CURSOR_ROW_RESIZE:
        case PTK_CURSOR_NS_RESIZE:
        case PTK_CURSOR_N_RESIZE:
        case PTK_CURSOR_S_RESIZE:
                glyph = XC_sb_v_double_arrow;
                break;
        case PTK_CURSOR_NW_RESIZE:
        case PTK_CURSOR_NWSE_RESIZE:
                glyph = XC_top_left_corner;
                break;
        case PTK_CURSOR_NE_RESIZE:
        case PTK_CURSOR_NESW_RESIZE:
                glyph = XC_top_right_corner;
                break;
        case PTK_CURSOR_SE_RESIZE:
                glyph = XC_bottom_right_corner;
                break;
        case PTK_CURSOR_SW_RESIZE:
                glyph = XC_bottom_left_corner;
                break;
        default:
                glyph = XC_left_ptr;
                break;
        }
        x11_app.cursor_shapes[type] = XCreateFontCursor(x11_app.display, glyph);
        return x11_app.cursor_shapes[type];
}

static void ptk_x11window__set_cursor(ptk_window_t *wnd,
                                      ptk_cursor_type_t cursor)
{
        if (wnd->cursor == cursor) {
                return;
        }
        wnd->cursor = cursor;
        XDefineCursor(x11_app.display, wnd->handle,
                      ptk_x11window__get_shape(cursor));
        XFlush(x11_app.display);
}

static ptk_cursor_type_t ptk_x11window__get_cursor(ptk_window_t *wnd)
{
        return wnd->cursor;
}

static void ptk_x11window__show(ptk_window_t *wnd)
{
        XMapWindow(x11_app.display, wnd->handle);
        wnd->visible = true;
        if (wnd->maximized) {
                ptk_x11window__apply_maximized(wnd);
        }
}

static void ptk_x11window__hide(ptk_window_t *wnd)
{
        XUnmapWindow(x11_app.display, wnd->handle);
        wnd->visible = false;
}

static ptk_window_paint_t *ptk_x11window__begin_paint(ptk_window_t *wnd,
                                                      pd_rect_t *rect)
{
        pd_context_t *paint;

        paint = malloc(sizeof(pd_context_t));
        paint->rect = *rect;
        paint->with_alpha = false;
        pd_canvas_init(&paint->canvas);
        pd_rect_correct(&paint->rect, wnd->width, wnd->height);
        pd_canvas_quote(&paint->canvas, &wnd->fb, &paint->rect);
        pd_canvas_clear(&paint->canvas, pd_rgb(255, 255, 255));
        return paint;
}

static void ptk_x11window__end_paint(ptk_window_t *wnd,
                                     ptk_window_paint_t *paint)
{
        pd_rect_t *rect;

        rect = malloc(sizeof(pd_rect_t));
        *rect = paint->rect;
        list_append(&wnd->rects, rect);
        pd_canvas_init(&paint->canvas);
        free(paint);
}

static void ptk_x11window__present(ptk_window_t *wnd)
{
        list_node_t *node;
        list_t rects;
        pd_rect_t *rect;

        if (!wnd->gc || !wnd->ximage) {
                return;
        }
        list_create(&rects);
        list_concat(&rects, &wnd->rects);
        for (list_each(node, &rects)) {
                rect = node->data;
                XPutImage(x11_app.display, wnd->handle, wnd->gc, wnd->ximage,
                          rect->x, rect->y, rect->x, rect->y, rect->width,
                          rect->height);
        }
        list_destroy(&rects, free);
}

static void ptk_x11app_present(void)
{
        list_node_t *node;

        for (list_each(node, &x11_app.windows)) {
                ptk_x11window__present(node->data);
        }
}

static int ptk_x11app_init(const wchar_t *name)
{
        x11_app.display = XOpenDisplay(NULL);
        if (!x11_app.display) {
                return -1;
        }
        x11_app.screen = DefaultScreen(x11_app.display);
        x11_app.win_root = RootWindow(x11_app.display, x11_app.screen);
        x11_app.win_events = XCreateSimpleWindow(
            x11_app.display, x11_app.win_root, 0, 0, 10, 10, 0, 0, 0);
        x11_app.cmap = DefaultColormap(x11_app.display, x11_app.screen);
        x11_app.wm_delete =
            XInternAtom(x11_app.display, "WM_DELETE_WINDOW", false);
        x11_app.wm_exit = XInternAtom(x11_app.display, "WM_EXIT", false);
        x11_app.net_wm_icon =
            XInternAtom(x11_app.display, "_NET_WM_ICON", false);
        XSelectInput(x11_app.display, x11_app.win_events, StructureNotifyMask);
        return 0;
}

static int ptk_x11app_destroy(void)
{
        int i;

        list_destroy_without_node(
            &x11_app.windows,
            (list_item_destructor_t)ptk_x11window__on_destroy);
        for (i = 0; i < PTK_CURSOR_TOTAL; ++i) {
                if (x11_app.cursor_shapes[i] != None) {
                        XFreeCursor(x11_app.display, x11_app.cursor_shapes[i]);
                        x11_app.cursor_shapes[i] = None;
                }
        }
        XCloseDisplay(x11_app.display);
        return 0;
}

static void ptk_x11app_exit(int exit_code)
{
        XEvent xe = { 0 };

        xe.xclient.type = ClientMessage;
        xe.xclient.data.l[0] = x11_app.wm_exit;
        xe.xclient.serial = 0;
        xe.xclient.send_event = 1;
        xe.xclient.format = 32;
        xe.xclient.window = x11_app.win_events;
        XSendEvent(x11_app.display, x11_app.win_events, 0, NoEventMask, &xe);
}

Display *ptk_x11_get_display(void)
{
        return x11_app.display;
}

Window ptk_x11_get_main_window(void)
{
        return x11_app.win_events;
}

void ptk_x11app_driver_init(ptk_app_driver_t *driver)
{
        driver->init = ptk_x11app_init;
        driver->destroy = ptk_x11app_destroy;
        driver->process_events = x11_ptk_process_native_events;
        driver->on_event = x11_ptk_add_native_event_listener;
        driver->off_event = x11_ptk_remove_native_event_listener;
        driver->create_window = ptk_x11window__create;
        driver->get_window = ptk_x11app_get_window_by_handle;
        driver->get_screen_width = x11_ptk_screen_get_width;
        driver->get_screen_height = x11_ptk_screen_get_height;
        driver->present = ptk_x11app_present;
        driver->exit = ptk_x11app_exit;
}

void ptk_x11window_driver_init(ptk_window_driver_t *driver)
{
        driver->show = ptk_x11window__show;
        driver->hide = ptk_x11window__hide;
        driver->close = ptk_x11window__close;
        driver->destroy = ptk_x11window__destroy;
        driver->activate = ptk_x11window__activate;
        driver->set_title = ptk_x11window__set_title;
        driver->set_icons = ptk_x11window__set_icons;
        driver->set_position = ptk_x11window__set_position;
        driver->get_position = ptk_x11window__get_position;
        driver->set_size = ptk_x11window__set_size;
        driver->set_maximized = ptk_x11window__set_maximized;
        driver->get_width = ptk_x11window__get_width;
        driver->get_height = ptk_x11window__get_height;
        driver->is_maximized = ptk_x11window__is_maximized;
        driver->is_visible = ptk_x11window__is_visible;
        driver->get_handle = ptk_x11window__get_handle;
        driver->set_max_width = ptk_x11window__set_max_width;
        driver->set_max_height = ptk_x11window__set_max_height;
        driver->set_min_width = ptk_x11window__set_min_width;
        driver->set_min_height = ptk_x11window__set_min_height;
        driver->begin_paint = ptk_x11window__begin_paint;
        driver->end_paint = ptk_x11window__end_paint;
        driver->present = ptk_x11window__present;
        driver->set_cursor = ptk_x11window__set_cursor;
        driver->get_cursor = ptk_x11window__get_cursor;
}

#endif
