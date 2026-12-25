/* Loads a page in a headless view, which starts the network and the web process.  The page's layout, style and JavaScript
   write its title, a loop is long enough for the optimizing compilers, and the drawn page has the colours asked for. */
#include <stdio.h>
#include <string.h>
#include <wpe/headless/wpe-headless.h>
#include <wpe/webkit.h>

static const char html[] =
    "<!doctype html><title>start</title><style>body{margin:0;background:#fff}#a{width:50%;height:40px}"
    "#b{width:200px;height:100px;background:#1e90ff}.g{display:grid;grid-template-columns:1fr 2fr}</style>"
    "<div id=b></div><div id=a>Hello</div><div class=g><p id=p>x</p><p id=q>y</p></div><script>"
    "class P{#v=1;get v(){return this.#v}};var r=[];"
    "document.querySelectorAll('p').forEach(e=>r.push(Math.round(e.getBoundingClientRect().width)));"
    "var s=0;for(let i=0;i<3e6;i++)s=(s*31+i)|0;"
    "document.title='w='+innerWidth+' a='+a.offsetWidth+'x'+a.offsetHeight+' grid='+r.join('/')+"
    "' color='+getComputedStyle(b).backgroundColor+' v='+new P().v+' re='+'abc123'.replace(/(\\d+)/u,'<$1>')+"
    "' json='+JSON.stringify({a:[1.5,null]})+' s='+s;</script>";
static const char expected[] = "w=1024 a=512x40 grid=341/683 color=rgb(30, 144, 255) v=1 re=abc<123> "
                               "json={\"a\":[1.5,null]} s=637018976";

static GMainLoop *loop;
static gboolean title_right, colours_right;

static void quit_when_done(void)
{
    if (title_right && colours_right)
        g_main_loop_quit(loop);
}

static void title_changed(WebKitWebView *view, GParamSpec *property, gpointer data)
{
    const char *title = webkit_web_view_get_title(view);
    printf("title: %s\n", title);
    title_right = title && strcmp(title, expected) == 0;
    quit_when_done();
}

/* the pixel (B, G, R, A in memory) at `x`, `y` */
static guint32 pixel(const guint8 *bytes, gsize stride, int x, int y)
{
    guint32 value;
    memcpy(&value, bytes + stride * y + 4 * x, sizeof value);
    return value & 0xffffff;
}

static void buffer_rendered(WPEView *view, WPEBuffer *buffer, gpointer data)
{
    GError *error = NULL;
    GBytes *pixels = wpe_buffer_import_to_pixels(buffer, &error);
    if (!pixels) {
        printf("no pixels: %s\n", error->message);
        g_clear_error(&error);
        return;
    }
    int height = wpe_buffer_get_height(buffer);
    gsize size = 0;
    const guint8 *bytes = g_bytes_get_data(pixels, &size);
    gsize stride = size / height;
    guint32 box = pixel(bytes, stride, 100, 50), beside = pixel(bytes, stride, 300, 50);
    int dark = 0;
    for (int y = 100; y < 140; y++)
        for (int x = 0; x < 60; x++)
            dark += (pixel(bytes, stride, x, y) & 0xff) < 100;
    printf("drawn: %dx%d box %06x beside %06x dark pixels of the text %d\n", wpe_buffer_get_width(buffer), height, box,
           beside, dark);
    colours_right = box == 0x1e90ff && beside == 0xffffff && dark > 20;
    quit_when_done();
}

static void process_ended(WebKitWebView *view, WebKitWebProcessTerminationReason reason, gpointer data)
{
    printf("the web process ended: %d\n", reason);
    g_main_loop_quit(loop);
}

static gboolean too_late(gpointer data)
{
    printf("too late\n");
    g_main_loop_quit(loop);
    return G_SOURCE_REMOVE;
}

int main(void)
{
    loop = g_main_loop_new(NULL, FALSE);
    WPEDisplay *display = wpe_display_headless_new();
    WebKitWebView *view = g_object_new(WEBKIT_TYPE_WEB_VIEW, "display", display, NULL);
    g_signal_connect(view, "notify::title", G_CALLBACK(title_changed), NULL);
    g_signal_connect(view, "web-process-terminated", G_CALLBACK(process_ended), NULL);
    g_signal_connect(webkit_web_view_get_wpe_view(view), "buffer-rendered", G_CALLBACK(buffer_rendered), NULL);
    webkit_web_view_load_html(view, html, "http://localhost/");
    g_timeout_add_seconds(60, too_late, NULL);
    g_main_loop_run(loop);
    return !(title_right && colours_right);
}
