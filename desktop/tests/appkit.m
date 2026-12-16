// View-only smoke test. Replaces Rust callbacks. Never drives other applications.
#define AIR_VIEW_TEST
#import "../src/panel.m"
static void test_event(int code, const char *input) {
    if (code == Tick) air_render("仅预演", "就绪", true, false, false);
    if (code == Ask) {
        NSCAssert(!strcmp(input, "向下滚动"), @"UTF-8");
        air_render("逐步确认", "测试，未执行", false, true, false);
    }
    if (code != Tick) printf("%d\n", code);
}
int main(void) {
    air_run(test_event);
    return 0;
}
