typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef signed int s32;

#define PACKED __attribute__((packed))

enum {
    SCREEN_WIDTH = 80,
    SCREEN_HEIGHT = 25,
    W = SCREEN_WIDTH,
    H = SCREEN_HEIGHT,
    MAX_CELLS = W * H
};

typedef enum {
    UP,
    DOWN,
    LEFT,
    RIGHT
} Direction;

typedef struct PACKED {
    u16 offset_low;
    u16 selector;
    u8 zero;
    u8 flags;
    u16 offset_high;
} IDTEntry;

typedef struct PACKED {
    u16 limit;
    u32 base;
} IDTPointer;

extern void idt_load(const IDTPointer *ptr);
extern void irq0_stub(void);
extern void irq1_stub(void);

static IDTEntry g_idt[256];
static IDTPointer g_idt_ptr;

static volatile u16 *const VGA_MEMORY = (volatile u16 *)0xB8000;

static volatile u32 g_timer_ticks = 0;
static volatile u32 g_pending_direction = RIGHT;
static volatile int g_has_pending_direction = 0;
static volatile int g_quit_requested = 0;
static u8 g_keyboard_extended = 0;

static u8 g_snake_x[MAX_CELLS];
static u8 g_snake_y[MAX_CELLS];
static s32 g_snake_length = 0;
static Direction g_direction = RIGHT;
static s32 g_food_x = -1;
static s32 g_food_y = -1;
static u32 g_rng_state = 0xC0DEF00Du;

enum {
    COLOR_PLAIN = 0x07
};

static inline void outb(u16 port, u8 value) {
    __asm__ volatile ("outb %0, %1" : : "a"(value), "Nd"(port));
}

static inline u8 inb(u16 port) {
    u8 value;
    __asm__ volatile ("inb %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}

static inline void io_wait(void) {
    outb(0x80, 0);
}

static inline void enable_interrupts(void) {
    __asm__ volatile ("sti");
}

static inline void disable_interrupts(void) {
    __asm__ volatile ("cli");
}

static inline void cpu_halt(void) {
    __asm__ volatile ("hlt");
}

static void qemu_exit(u8 code) {
    outb(0xF4, code);
}

static void halt_forever(void) {
    disable_interrupts();
    qemu_exit(0);
    for (;;) {
        cpu_halt();
    }
}

static void clear_screen() {
    u16 cell = ((u16)COLOR_PLAIN << 8) | (u16)' ';
    s32 i;

    for (i = 0; i < SCREEN_WIDTH * SCREEN_HEIGHT; i++) {
        VGA_MEMORY[i] = cell;
    }
}

static void draw_char(s32 x, s32 y, char ch, u8 attribute) {
    if (x < 0 || x >= SCREEN_WIDTH || y < 0 || y >= SCREEN_HEIGHT) {
        return;
    }

    VGA_MEMORY[y * SCREEN_WIDTH + x] = ((u16)attribute << 8) | (u8)ch;
}

static void set_idt_entry(u8 vector, void (*handler)(void)) {
    u32 address = (u32)handler;

    g_idt[vector].offset_low = (u16)(address & 0xFFFFu);
    g_idt[vector].selector = 0x08;
    g_idt[vector].zero = 0;
    g_idt[vector].flags = 0x8E;
    g_idt[vector].offset_high = (u16)(address >> 16);
}

static void install_idt(void) {
    s32 i;

    for (i = 0; i < 256; i++) {
        g_idt[i].offset_low = 0;
        g_idt[i].selector = 0;
        g_idt[i].zero = 0;
        g_idt[i].flags = 0;
        g_idt[i].offset_high = 0;
    }

    set_idt_entry(32, irq0_stub);
    set_idt_entry(33, irq1_stub);

    g_idt_ptr.limit = (u16)(sizeof(g_idt) - 1);
    g_idt_ptr.base = (u32)g_idt;
    idt_load(&g_idt_ptr);
}

static void initialize_pic(void) {
    outb(0x20, 0x11);
    io_wait();
    outb(0xA0, 0x11);
    io_wait();

    outb(0x21, 0x20);
    io_wait();
    outb(0xA1, 0x28);
    io_wait();

    outb(0x21, 0x04);
    io_wait();
    outb(0xA1, 0x02);
    io_wait();

    outb(0x21, 0x01);
    io_wait();
    outb(0xA1, 0x01);
    io_wait();

    outb(0x21, 0xFC);
    outb(0xA1, 0xFF);
}

static void initialize_pit(u32 frequency_hz) {
    u16 divisor = (u16)(1193182u / frequency_hz);

    outb(0x43, 0x36);
    outb(0x40, (u8)(divisor & 0xFFu));
    outb(0x40, (u8)(divisor >> 8));
}

static int is_opposite(Direction a, Direction b) {
    return (a == UP && b == DOWN) ||
           (a == DOWN && b == UP) ||
           (a == LEFT && b == RIGHT) ||
           (a == RIGHT && b == LEFT);
}

static void queue_direction(Direction direction) {
    g_pending_direction = (u32)direction;
    g_has_pending_direction = 1;
}

static void apply_pending_direction(void) {
    if (!g_has_pending_direction) {
        return;
    }

    if (!is_opposite(g_direction, (Direction)g_pending_direction)) {
        g_direction = (Direction)g_pending_direction;
    }

    g_has_pending_direction = 0;
}

static u32 random_next(void) {
    g_rng_state = g_rng_state * 1664525u + 1013904223u + g_timer_ticks;
    return g_rng_state;
}

static int snake_contains_until(s32 limit, s32 x, s32 y) {
    s32 i;

    for (i = 0; i < limit; i++) {
        if ((s32)g_snake_x[i] == x && (s32)g_snake_y[i] == y) {
            return 1;
        }
    }

    return 0;
}

static int snake_index_at(s32 x, s32 y) {
    s32 i;

    for (i = 0; i < g_snake_length; i++) {
        if ((s32)g_snake_x[i] == x && (s32)g_snake_y[i] == y) {
            return i;
        }
    }

    return -1;
}

static int spawn_food(void) {
    s32 attempts = 0;

    if (g_snake_length >= MAX_CELLS) {
        g_food_x = -1;
        g_food_y = -1;
        return 0;
    }

    do {
        g_food_x = (s32)(random_next() % W);
        g_food_y = (s32)(random_next() % H);
        attempts++;
    } while (snake_contains_until(g_snake_length, g_food_x, g_food_y) &&
             attempts < MAX_CELLS * 2);

    if (snake_contains_until(g_snake_length, g_food_x, g_food_y)) {
        s32 y;
        s32 x;

        for (y = 0; y < H; y++) {
            for (x = 0; x < W; x++) {
                if (!snake_contains_until(g_snake_length, x, y)) {
                    g_food_x = x;
                    g_food_y = y;
                    return 1;
                }
            }
        }

        g_food_x = -1;
        g_food_y = -1;
        return 0;
    }

    return 1;
}

static void start_new_game(void) {
    s32 start_x = W / 2;
    s32 start_y = H / 2;

    g_snake_length = 3;
    g_snake_x[0] = (u8)start_x;
    g_snake_y[0] = (u8)start_y;
    g_snake_x[1] = (u8)(start_x - 1);
    g_snake_y[1] = (u8)start_y;
    g_snake_x[2] = (u8)(start_x - 2);
    g_snake_y[2] = (u8)start_y;
    g_direction = RIGHT;
    g_pending_direction = RIGHT;
    g_has_pending_direction = 0;
    g_rng_state ^= (g_timer_ticks + 0x9E3779B9u);
    spawn_food();
}

static void step_game(void) {
    s32 next_x = (s32)g_snake_x[0];
    s32 next_y = (s32)g_snake_y[0];
    int growing;
    s32 body_limit;
    s32 i;

    switch (g_direction) {
        case UP:
            next_y--;
            break;
        case DOWN:
            next_y++;
            break;
        case LEFT:
            next_x--;
            break;
        case RIGHT:
            next_x++;
            break;
    }

    if (next_x < 0 || next_x >= W || next_y < 0 || next_y >= H) {
        halt_forever();
        return;
    }

    growing = (next_x == g_food_x && next_y == g_food_y);
    body_limit = growing ? g_snake_length : (g_snake_length - 1);

    if (snake_contains_until(body_limit, next_x, next_y)) {
        halt_forever();
        return;
    }

    if (growing && g_snake_length < MAX_CELLS) {
        g_snake_length++;
    }

    for (i = g_snake_length - 1; i > 0; i--) {
        g_snake_x[i] = g_snake_x[i - 1];
        g_snake_y[i] = g_snake_y[i - 1];
    }

    g_snake_x[0] = (u8)next_x;
    g_snake_y[0] = (u8)next_y;

    if (growing) {
        if (!spawn_food()) {
            halt_forever();
        }
    }
}

static void render(void) {
    s32 x;
    s32 y;

    clear_screen();

    for (y = 0; y < H; y++) {
        for (x = 0; x < W; x++) {
            s32 index = snake_index_at(x, y);

            if (index == 0) {
                draw_char(x, y, 'O', COLOR_PLAIN);
            } else if (index > 0) {
                draw_char(x, y, 'o', COLOR_PLAIN);
            } else if (x == g_food_x && y == g_food_y) {
                draw_char(x, y, '*', COLOR_PLAIN);
            }
        }
    }
}

static void handle_scancode(u8 scancode) {
    if (scancode == 0xE0) {
        g_keyboard_extended = 1;
        return;
    }

    if ((scancode & 0x80u) != 0) {
        g_keyboard_extended = 0;
        return;
    }

    g_rng_state ^= ((u32)scancode << 16) ^ g_timer_ticks;

    if (g_keyboard_extended) {
        g_keyboard_extended = 0;

        switch (scancode) {
            case 0x48:
                queue_direction(UP);
                break;
            case 0x50:
                queue_direction(DOWN);
                break;
            case 0x4B:
                queue_direction(LEFT);
                break;
            case 0x4D:
                queue_direction(RIGHT);
                break;
            default:
                break;
        }
        return;
    }

    switch (scancode) {
        case 0x11:
            queue_direction(UP);
            break;
        case 0x1F:
            queue_direction(DOWN);
            break;
        case 0x1E:
            queue_direction(LEFT);
            break;
        case 0x20:
            queue_direction(RIGHT);
            break;
        case 0x10:
        case 0x01:
            g_quit_requested = 1;
            break;
        default:
            break;
    }
}

void irq0_handler(void) {
    g_timer_ticks++;
    outb(0x20, 0x20);
}

void irq1_handler(void) {
    u8 scancode = inb(0x60);

    handle_scancode(scancode);
    outb(0x20, 0x20);
}

void kernel_main(void) {
    u32 last_step_tick;

    clear_screen();

    install_idt();
    initialize_pic();
    initialize_pit(50);
    start_new_game();
    render();

    last_step_tick = g_timer_ticks;
    enable_interrupts();

    for (;;) {
        if (g_quit_requested) {
            halt_forever();
        }

        disable_interrupts();

        apply_pending_direction();
        if ((u32)(g_timer_ticks - last_step_tick) >= 6) {
            last_step_tick = g_timer_ticks;
            step_game();
            render();
        }

        enable_interrupts();

        cpu_halt();
    }
}
