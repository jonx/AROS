/*
    Copyright (C) 2026 John KNIPPER <code@jkn.me>

    Desc: What every layer sees of the screen, across random operations on
          visible and hidden layers.

    A hidden layer covers nothing, so moving or sizing it must leave the
    layers behind it as they are, and a layer placed next to it must get the
    screen that is left at that depth. After each operation the test checks

      regions  VisibleRegion of a visible layer is the screen without the
               shapes of the visible layers in front of it, that of a hidden
               layer is empty
      content  a pixel shows the front most visible layer there, with what
               that layer drew before the operation; a hidden layer drawing
               through a clip region shows nothing
      drawing  the same after every layer drew itself again
      order    MoveLayerInFrontOf() put the layer directly in front

    The layers live in a Layer_Info and a bitmap of the test's own; no
    window is touched. With "children", two of the layers are children of
    two others.

    Usage: hiddenlayers [seed] [operations] [children]
*/

#include <dos/dos.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/layers.h>
#include <graphics/clip.h>
#include <graphics/layers.h>
#include <graphics/layersext.h>
#include <graphics/regions.h>
#include <graphics/rpattr.h>
#include <stdio.h>
#include <stdlib.h>

#define SCRW 160
#define SCRH 120
#define COUNT 6
#define PARENTS 2       /* with children: layers 4 and 5 belong to 0 and 1 */

static struct Layer_Info *li;
static struct BitMap *bm;
static struct RastPort whole;
static struct Layer *layers[COUNT];
static unsigned long state = 1;
static int bad, children;

static int rnd(int n)
{
    state = state * 1103515245UL + 12345UL;
    return (int)((state >> 16) & 0x7fff) % n;
}

static int pen(struct Layer *l)
{
    int i;

    for (i = 0; i < COUNT; i++)
        if (layers[i] == l)
            return i + 1;
    return 0;
}

static void draw(struct Layer *l)
{
    SetAPen(l->rp, pen(l));
    RectFill(l->rp, 0, 0, l->Width - 1, l->Height - 1);
}

/* What the layer may cover: its rectangle inside those of its parents */
static struct Rectangle shape(struct Layer *l)
{
    struct Rectangle s = l->bounds;

    for (l = l->parent; l && pen(l); l = l->parent)
    {
        if (s.MinX < l->bounds.MinX) s.MinX = l->bounds.MinX;
        if (s.MinY < l->bounds.MinY) s.MinY = l->bounds.MinY;
        if (s.MaxX > l->bounds.MaxX) s.MaxX = l->bounds.MaxX;
        if (s.MaxY > l->bounds.MaxY) s.MaxY = l->bounds.MaxY;
    }
    return s;
}

static struct Layer *top_at(int x, int y)
{
    struct Layer *l;

    for (l = li->top_layer; l; l = l->back)
        if (pen(l) && l->visible)
        {
            struct Rectangle s = shape(l);

            if (x >= s.MinX && x <= s.MaxX && y >= s.MinY && y <= s.MaxY)
                return l;
        }
    return NULL;
}

static BOOL regions(const char *op)
{
    struct Rectangle screen = { 0, 0, SCRW - 1, SCRH - 1 };
    struct Region *left = NewRegion();
    struct Layer *l;
    BOOL ok = TRUE;

    OrRectRegion(left, &screen);
    for (l = li->top_layer; l; l = l->back)
    {
        if (!pen(l))
            continue;
        if (l->visible ? !AreRegionsEqual(left, l->VisibleRegion) : l->VisibleRegion->RegionRectangle != NULL)
        {
            printf("  %s: layer %d (%s) has the wrong VisibleRegion%s\n", op, pen(l),
                l->visible ? "visible" : "hidden", l->VisibleRegion->RegionRectangle ? "" : ", empty");
            ok = FALSE;
        }
        if (l->visible)
        {
            struct Rectangle s = shape(l);

            if (s.MinX <= s.MaxX && s.MinY <= s.MaxY)
                ClearRectRegion(left, &s);
        }
    }
    DisposeRegion(left);
    return ok;
}

/* grown: the layer that got bigger, its new part is backfilled (0) until it draws */
static BOOL pixels(const char *op, const char *when, struct Layer *grown, int oldw, int oldh)
{
    int x, y, wrong = 0, fx = 0, fy = 0, fgot = 0, fwant = 0;

    for (y = 0; y < SCRH; y += 3)
        for (x = 0; x < SCRW; x += 3)
        {
            struct Layer *l = top_at(x, y);
            int want = l ? pen(l) : 0, got = ReadPixel(&whole, x, y);

            if (l && l == grown && (x - l->bounds.MinX >= oldw || y - l->bounds.MinY >= oldh))
                want = 0;
            if (got != want && !wrong++)
                fx = x, fy = y, fgot = got, fwant = want;
        }
    if (wrong)
        printf("  %s: %d wrong pixels %s, first %d,%d shows %d instead of %d\n", op, wrong, when, fx, fy, fgot, fwant);
    return !wrong;
}

/* Every hidden layer draws through a clip region: nothing of it may show */
static void draw_hidden_clipped(void)
{
    int i;

    for (i = 0; i < COUNT; i++)
        if (!layers[i]->visible)
        {
            struct Rectangle part = { 2, 2, layers[i]->Width / 2, layers[i]->Height - 3 };
            struct Region *clip = NewRegion();

            OrRectRegion(clip, &part);
            InstallClipRegion(layers[i], clip);
            draw(layers[i]);
            InstallClipRegion(layers[i], NULL);
            DisposeRegion(clip);
        }
}

static struct Layer *create(int hidden, struct Layer *parent)
{
    struct TagItem tags[] = { { LA_Hidden, hidden }, { parent ? LA_ChildOf : TAG_IGNORE, (IPTR)parent }, { TAG_DONE, 0 } };
    int w = 20 + rnd(60), h = 20 + rnd(50), x = rnd(SCRW - w), y = rnd(SCRH - h);

    return CreateUpfrontLayerTagList(li, bm, x, y, x + w - 1, y + h - 1, LAYERSMART, tags);
}

int main(int argc, char **argv)
{
    unsigned long seed = argc > 1 ? strtoul(argv[1], NULL, 0) : 1;
    int ops = argc > 2 ? atoi(argv[2]) : 300, n, i, rc = RETURN_FAIL;
    char op[80];

    state = seed;
    children = argc > 3;
    setvbuf(stdout, NULL, _IOLBF, 512);
    li = NewLayerInfo();
    bm = AllocBitMap(SCRW, SCRH, 4, BMF_CLEAR, NULL);
    if (!li || !bm)
        goto done;
    InitRastPort(&whole);
    whole.BitMap = bm;
    for (i = 0; i < COUNT; i++)
    {
        if (!(layers[i] = create(i & 1, children && i >= COUNT - PARENTS ? layers[i - COUNT + PARENTS] : NULL)))
            goto done;
        draw(layers[i]);
    }
    if (!regions("creation") || !pixels("creation", "after drawing", NULL, 0, 0))
        bad++;

    for (n = 0; n < ops && bad < 5; n++)
    {
        struct Layer *l = layers[rnd(COUNT)], *other = layers[rnd(COUNT)], *grown = NULL, *behind;
        const char *vis = l->visible ? "visible" : "hidden";
        int oldw = l->Width, oldh = l->Height, dx, dy, dw, dh;
        BOOL ok, order = TRUE;

        switch (rnd(8))
        {
        case 0: case 1:
            dw = 20 + rnd(60) - l->Width; dh = 20 + rnd(50) - l->Height;
            dx = rnd(SCRW - l->Width - dw) - l->bounds.MinX; dy = rnd(SCRH - l->Height - dh) - l->bounds.MinY;
            if (rnd(2)) dw = dh = 0;
            if (l->bounds.MaxX + dx + dw >= SCRW || l->bounds.MaxY + dy + dh >= SCRH) dx = dy = dw = dh = 0;
            snprintf(op, sizeof(op), "%d move/size %s %d by %d,%d %d,%d", n, vis, pen(l), dx, dy, dw, dh);
            MoveSizeLayer(l, dx, dy, dw, dh);
            grown = l;
            break;
        case 2: case 3:
            snprintf(op, sizeof(op), "%d %s %d", n, l->visible ? "hide" : "show", pen(l));
            ChangeLayerVisibility(l, !l->visible);
            break;
        case 4:
            snprintf(op, sizeof(op), "%d %s %d to the front", n, vis, pen(l));
            UpfrontLayer(0, l);
            break;
        case 5:
            snprintf(op, sizeof(op), "%d %s %d to the back", n, vis, pen(l));
            BehindLayer(0, l);
            break;
        case 6:
            if (l == other || l->parent != other->parent)
                continue;
            snprintf(op, sizeof(op), "%d %s %d in front of %s %d", n, vis, pen(l), other->visible ? "visible" : "hidden", pen(other));
            MoveLayerInFrontOf(l, other);
            for (behind = l->back; behind && behind->parent != l->parent; behind = behind->back)
                ;
            if (behind != other)
            {
                printf("  %s: it is in front of %d\n", op, behind ? pen(behind) : -1);
                order = FALSE;
            }
            break;
        default:
            snprintf(op, sizeof(op), "%d new for %s %d", n, vis, pen(l));
            for (i = 0; layers[i] != l; i++)
                ;
            if (children && i < PARENTS)
                continue;
            other = pen(l->parent) ? l->parent : NULL;
            DeleteLayer(0, l);
            layers[i] = NULL;
            if (!(layers[i] = create(rnd(2), other)))
                goto done;
            draw(layers[i]);
            break;
        }
        ok = regions(op) && order;
        ok &= pixels(op, "before drawing", grown, oldw, oldh);
        draw_hidden_clipped();
        ok &= pixels(op, "after hidden layers drew", grown, oldw, oldh);
        for (i = 0; i < COUNT; i++)
            draw(layers[i]);
        ok &= pixels(op, "after drawing", NULL, 0, 0);
        if (!ok)
            bad++;
    }
    printf("hiddenlayers: seed %lu, %d operations, %d wrong: %s\n", seed, n, bad, bad ? "FAIL" : "PASS");
    rc = bad ? RETURN_ERROR : RETURN_OK;

done:
    if (rc == RETURN_FAIL)
        printf("hiddenlayers: out of memory: FAIL\n");
    for (i = COUNT - 1; i >= 0; i--)
        if (layers[i])
            DeleteLayer(0, layers[i]);
    if (bm)
        FreeBitMap(bm);
    if (li)
        DisposeLayerInfo(li);
    return rc;
}
