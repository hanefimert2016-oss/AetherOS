/* Integer box layout, bounded by DOM depth and 192 nodes. */
#include "falco_miniweb.h"
static i32 min(i32 a,i32 b){return a<b?a:b;}
static i32 max(i32 a,i32 b){return a>b?a:b;}
static i32 (*text_measure)(const char*,i32);
void fmw_set_text_measure(i32 (*measure)(const char*,i32)){text_measure=measure;}
i32 fmw_measure_text(const char*s,i32 size){
    if(text_measure)return text_measure(s,size);
    i32 n=0;for(;*s;s++)if(((u8)*s&0xc0u)!=0x80u)n++;
    return n*max(4,size*55/100);
}
static bool out_of_flow(const fmw_node_t*n){return n->pos==FMW_ABSOLUTE||n->pos==FMW_FIXED;}
static i32 width_of(const fmw_node_t*n,i32 avail){
    i32 w=n->width?(n->width_pct?avail*n->width/100:n->width):avail;
    if(n->max_width)w=min(w,n->max_width);return max(1,min(avail,w));
}
static i32 off(const fmw_node_t*n,u32 side,i32 basis){
    return n->offset_pct&(1u<<side)?n->offset[side]*basis/100:n->offset[side];
}
static i32 specified_height(const fmw_node_t*n,i32 parent_height,i32 viewport_height,i32 w){
    if(n->height){
        if(n->height_unit==2)return n->height*viewport_height/100;
        if(n->height_unit==1)return parent_height>0?n->height*parent_height/100:0;
        return n->height;
    }
    return n->aspect_milli?max(1,w*1000/n->aspect_milli):0;
}
static i32 first_child[FMW_NODES+1],last_child[FMW_NODES+1],next_child[FMW_NODES];
static void index_children(const fmw_page_t*p){
    for(u32 i=0;i<=p->count;i++)first_child[i]=last_child[i]=-1;
    for(u32 i=0;i<p->count;i++){
        i32 parent=p->nodes[i].parent;
        next_child[i]=-1;if(parent< -1||parent>=(i32)i)continue;
        i32 slot=parent+1;if(last_child[slot]<0)first_child[slot]=(i32)i;
        else next_child[last_child[slot]]=(i32)i;last_child[slot]=(i32)i;
    }
}
static void translate(const fmw_page_t*p,fmw_box_t*b,i32 id,i32 dx,i32 dy){
    b[id].x+=dx;b[id].y+=dy;b[id].text_y+=dy;
    for(i32 i=first_child[id+1];i>=0;i=next_child[i])if(b[i].valid&&!out_of_flow(&p->nodes[i]))translate(p,b,(i32)i,dx,dy);
}
/* Bounded per-depth workspace and intrinsic-width cache. No heap or
 * recursive arrays on the kernel stack. Layout remains synchronous. */
static i32 child_ids[FMW_DEPTH+1u][FMW_NODES],child_widths[FMW_DEPTH+1u][FMW_NODES],natural[FMW_NODES];
static i32 viewport_h;
static bool simple_inline(const fmw_page_t*p,i32 id){
    const fmw_node_t*n=&p->nodes[id];if(!n->text[0]||n->display!=FMW_BLOCK)return false;
    for(const char*q=n->text;*q;q++)if(*q=='\n')return false;
    bool child=false;
    for(i32 j=first_child[id+1];j>=0;j=next_child[j])if(!p->nodes[j].hidden){
        const fmw_node_t*c=&p->nodes[j];if(!c->inline_run||out_of_flow(c)||c->width||!c->text[0])return false;
        for(i32 k=first_child[j+1];k>=0;k=next_child[k])if(!p->nodes[k].hidden)return false;child=true;
    }return child;
}
static void intrinsic(const fmw_page_t*p){
    for(i32 i=(i32)p->count-1;i>=0;i--){
        const fmw_node_t*n=&p->nodes[i];
        if(n->hidden){natural[i]=0;continue;}
        i32 text=0;const char*b=n->text,*q=b;
        char line[224];
        while(1){if(*q=='\n'||!*q){u32 k=(u32)(q-b);if(k>=sizeof line)k=sizeof line-1;for(u32 j=0;j<k;j++)line[j]=b[j];line[k]=0;text=max(text,fmw_measure_text(line,n->font_px));if(!*q)break;b=q+1;}q++;}
        i32 child=0,number=0;bool inline_text=simple_inline(p,i),row=(n->display==FMW_FLEX&&!n->column)||inline_text;
        for(i32 j=first_child[i+1];j>=0;j=next_child[j])if(!p->nodes[j].hidden&&!out_of_flow(&p->nodes[j])){
            if(row){child+=natural[j]+(number?n->gap:0)+p->nodes[j].margin_left+p->nodes[j].margin_right;number++;}
            else child=max(child,natural[j]+p->nodes[j].margin_left+p->nodes[j].margin_right);
        }
        i32 w=(inline_text?text+child:max(text,child))+n->pad[1]+n->pad[3];
        if(n->svg_count&&!n->width)w=max(w,24);
        if(n->button)w=max(24,w);
        if(n->width&&!n->width_pct)w=n->width;
        if(n->max_width)w=min(w,n->max_width);
        natural[i]=max(1,min(w,8192));
    }
}
/* Distribute flexible columns using their fr weights, freezing tracks
 * whose minimum exceeds their weighted share. Fixed minima may overflow
 * the grid (as CSS does); the renderer clips the viewport. */
static i32 grid_sizes(const fmw_node_t*s,i32 width,i32 gap,i32 items,i32*out){
    i32 count=max(1,min(s->grid_cols,FMW_GRID_TRACKS));
    if(s->grid_explicit&&s->grid_auto){
        i32 base=s->grid_tracks[0].base;
        count=max(1,min(FMW_GRID_TRACKS,(width+gap)/max(1,base+gap)));
        if(s->grid_auto==1)count=max(1,min(count,items));
    }
    count=min(count,max(1,width)); /* bounded small viewport */
    i32 available=max(0,width-gap*(count-1));
    i32 remaining=available,weight=0,minimum[FMW_GRID_TRACKS],fr[FMW_GRID_TRACKS];
    for(i32 i=0;i<count;i++){
        fmw_grid_track_t track={0,1000,0};
        if(s->grid_explicit)track=s->grid_tracks[s->grid_auto?0:i];
        minimum[i]=max(1,track.percent?(i32)((i64)width*track.base/10000):track.base);
        fr[i]=track.fr;out[i]=minimum[i];
        if(fr[i])weight+=fr[i];else remaining-=out[i];
    }
    /* At most count passes; no new allocations or recursion. */
    for(i32 pass=0;pass<count&&weight>0;pass++){
        bool froze=false;
        for(i32 i=0;i<count;i++)if(fr[i]&&((i64)remaining*fr[i]<(i64)minimum[i]*weight)){
            remaining-=minimum[i];weight-=fr[i];fr[i]=0;froze=true;
        }
        if(!froze)break;
    }
    remaining=max(0,remaining);
    for(i32 i=0;i<count;i++)if(fr[i]&&weight>0){
        i32 share=(i32)((i64)remaining*fr[i]/weight);
        out[i]=max(minimum[i],share);remaining=max(0,remaining-out[i]);weight-=fr[i];
    }
    return count;
}
static i32 children(const fmw_page_t*,fmw_box_t*,i32,const fmw_node_t*,i32,i32,i32,i32,u32);
static i32 node(const fmw_page_t*p,fmw_box_t*b,i32 id,i32 x,i32 y,i32 w,i32 parent_height,u32 depth){
    const fmw_node_t*n=&p->nodes[id];if(n->hidden||depth>FMW_DEPTH)return 0;
    w=max(1,w);
    i32 pl=min(n->pad[3],max(0,w-1)),pr=min(n->pad[1],max(0,w-pl-1)),pt=n->pad[0],pb=n->pad[2],inside=max(1,w-pl-pr);
    fmw_box_t*q=&b[id];q->x=x;q->y=y;q->w=w;q->valid=1;
    i32 step=max(8,n->font_px*(i32)n->line_height_pct/100);
    q->text_cols=inside; /* pixel width rather than approximate character count */
    i32 declared=specified_height(n,parent_height,viewport_h,w),definite=max(declared,n->min_height);
    if(n->svg_count){q->h=max(1,declared?declared:inside*1000/max(1,n->aspect_milli)+pt+pb);q->text_y=y+pt;q->text_rows=0;return q->h;}
    if(n->image_slot>=0&&n->image_width&&n->image_height){
        i32 iw=n->width?inside:min(inside,n->image_width);
        i32 ih=declared?max(1,declared-pt-pb):max(1,(i32)((u64)iw*n->image_height/n->image_width));
        q->h=max(n->min_height,ih+pt+pb);q->text_y=y+pt;q->text_rows=0;return q->h;
    }
    u32 at=0;char line[224];q->text_rows=0;
    while(fmw_text_line_px(n->text,at,inside,n->font_px,line,sizeof line,&at))q->text_rows++;
    q->text_y=y+pt;
    i32 used=q->text_rows*step;
    if(n->button&&used)used=max(used,20);
    if(q->text_rows==1&&simple_inline(p,id)&&natural[id]<=w){
        i32 cx=x+pl+fmw_measure_text(n->text,n->font_px),rowh=used;
        for(i32 j=first_child[id+1];j>=0;j=next_child[j])if(!p->nodes[j].hidden){
            i32 cw=natural[j];i32 h=node(p,b,(i32)j,cx,y+pt,cw,0,depth+1);rowh=max(rowh,h);cx+=cw;
        }
        q->h=max(definite,pt+pb+rowh);return max(1,q->h);
    }
    i32 content_height=definite?max(0,definite-pt-pb):0;
    i32 ch=children(p,b,id,n,x+pl,y+pt+used+(used?n->gap:0),inside,max(0,content_height-used),depth+1);
    if(ch&&used)used+=n->gap;
    i32 content=used+ch,measured=pt+pb+content;
    q->h=declared?max(n->min_height,declared):max(n->min_height,measured);
    if(!q->h&&!n->width&&n->bg==0xffffffffu&&n->pos==FMW_STATIC){q->valid=0;return 0;}
    /* A definite block size does not grow from overflowing descendants.
     * Align children inside the available content area, not the tallest
     * out-of-flow decoration. */
    if(content_height>content&&content>0&&(n->display==FMW_GRID||(n->display==FMW_FLEX&&!n->column))){
        i32 extra=content_height-content,delta=n->items==FMW_CENTER?extra/2:n->items==FMW_END?extra:0;
        if(delta){q->text_y+=delta;for(i32 j=first_child[id+1];j>=0;j=next_child[j])if(b[j].valid&&!out_of_flow(&p->nodes[j]))translate(p,b,(i32)j,0,delta);}
    }
    if(n->pos==FMW_RELATIVE){
        i32 dx=(n->offset_set&(1u<<FMW_LEFT))?off(n,FMW_LEFT,w):(n->offset_set&(1u<<FMW_RIGHT))?-off(n,FMW_RIGHT,w):0;
        i32 dy=(n->offset_set&(1u<<FMW_TOP))?off(n,FMW_TOP,q->h):(n->offset_set&(1u<<FMW_BOTTOM))?-off(n,FMW_BOTTOM,q->h):0;
        if(dx||dy)translate(p,b,id,dx,dy);
    }
    return max(1,q->h);
}
static i32 children(const fmw_page_t*p,fmw_box_t*b,i32 parent,const fmw_node_t*style,i32 x,i32 y,i32 w,i32 available_h,u32 depth){
    if(depth>FMW_DEPTH||w<1)return 0;
    i32*ids=child_ids[depth],count=0;
    for(i32 i=first_child[parent+1];i>=0;i=next_child[i])if(!p->nodes[i].hidden&&!out_of_flow(&p->nodes[i]))ids[count++]=(i32)i;
    if(!count)return 0;
    i32 gap=min(style->gap,max(0,w/4)),cy=y;
    if(style->display==FMW_BLOCK||(style->display==FMW_FLEX&&style->column)){
        for(i32 j=0;j<count;j++){
            i32 id=ids[j];const fmw_node_t*n=&p->nodes[id];
            i32 ml=min(n->margin_left,(w-1)/2),mr=min(n->margin_right,(w-1)/2),cw=width_of(n,max(1,w-ml-mr)),dx=ml;
            if(style->items==FMW_CENTER||n->auto_center)dx=(w-cw)/2;else if(style->items==FMW_END||n->margin_auto_left)dx=w-cw-mr;
            i32 h=node(p,b,id,x+dx,cy+n->margin_top,cw,available_h,depth);
            if(h)cy+=h+gap+n->margin_top+n->margin_bottom;
        }return cy>y?cy-y-gap:0;
    }
    if(style->display==FMW_GRID){
        i32 tracks[FMW_GRID_TRACKS],cols=grid_sizes(style,w,gap,count,tracks);
        i32 starts[FMW_GRID_TRACKS],at=0;for(i32 k=0;k<cols;k++){starts[k]=at;at+=tracks[k]+gap;}
        i32 j=0;
        while(j<count){
            i32 first=j,col=0,rowh=0;
            while(j<count){
                i32 id=ids[j];const fmw_node_t*n=&p->nodes[id];i32 span=max(1,min(cols,n->grid_span?n->grid_span:1));
                i32 start=n->grid_start?min(cols-1,n->grid_start-1):col;
                if(start<col||start+span>cols){if(j>first)break;start=0;}
                i32 cell=0;for(i32 k=0;k<span;k++)cell+=tracks[start+k]+(k?gap:0);
                i32 cw=width_of(n,cell),dx=(style->justify==FMW_CENTER||n->auto_center)?(cell-cw)/2:0;
                i32 h=node(p,b,id,x+starts[start]+dx,cy+n->margin_top,cw,available_h,depth);
                rowh=max(rowh,h+n->margin_top+n->margin_bottom);col=start+span;j++;if(col>=cols)break;
            }
            for(i32 k=first;k<j;k++){i32 id=ids[k];if(!b[id].valid)continue;const fmw_node_t*n=&p->nodes[id];i32 delta=max(0,rowh-b[id].h-n->margin_top-n->margin_bottom);if(style->items==FMW_CENTER)translate(p,b,id,0,delta/2);else if(style->items==FMW_END)translate(p,b,id,0,delta);}
            if(rowh)cy+=rowh+gap;
        }return cy>y?cy-y-gap:0;
    }
    i32 grid_widths[FMW_GRID_TRACKS],grid_count=0,grid_total=0;
    i32 j=0;
    while(j<count){
        i32*widths=child_widths[depth],first=j,nrow=0,total=0,grow=0;
        if(style->display==FMW_GRID){
            while(nrow<grid_count&&j<count){widths[nrow]=grid_widths[nrow];nrow++;j++;}
            /* Empty cells in a short final row do not change track positions. */
            total=grid_total;
        }else{
            /* Flex bases reflect real text and descendants rather than an
             * equal-width column for each item. Shrink an overflowing
             * non-wrapping row proportionally; never create surprise rows. */
            for(;j<count;j++){
                const fmw_node_t*n=&p->nodes[ids[j]];
                i32 cw=n->basis?min(w,n->basis):n->width?width_of(n,w):min(w,natural[ids[j]]);
                cw=max(1,cw);
                i32 outer=cw+n->margin_left+n->margin_right;
                if(nrow&&style->wrap&&total+gap+outer>w)break;
                widths[nrow++]=cw;total+=outer+(nrow>1?gap:0);grow+=n->grow;
            }
            if(total>w&&nrow){
                i32 base=0,margin=0;
                for(i32 k=0;k<nrow;k++){const fmw_node_t*n=&p->nodes[ids[first+k]];base+=widths[k];margin+=n->margin_left+n->margin_right;}
                if(nrow>1)gap=min(gap,max(0,(w-margin-nrow)/(nrow-1)));
                i32 space_left=max(nrow,w-margin-(nrow-1)*gap),remaining=base;
                total=margin+(nrow-1)*gap;
                for(i32 k=0;k<nrow;k++){i32 old=widths[k];widths[k]=max(1,remaining?(i32)((i64)space_left*old/remaining):1);space_left-=widths[k];remaining-=old;total+=widths[k];}
            }
        }
        if(!nrow)break;
        i32 free=max(0,w-total),extra_gap=gap,offset=0;
        if(grow){i32 remain=free,g=grow;for(i32 k=0;k<nrow;k++){i32 ng=p->nodes[ids[first+k]].grow;if(ng&&g){i32 add=remain*ng/g;widths[k]+=add;remain-=add;g-=ng;}}free=remain;}
        i32 autos=0;for(i32 k=0;k<nrow;k++){const fmw_node_t*n=&p->nodes[ids[first+k]];autos+=n->margin_auto_left+n->margin_auto_right;}
        i32 auto_space=autos?free/autos:0;if(autos)free=0;
        if(style->justify==FMW_CENTER)offset=free/2;
        else if(style->justify==FMW_END)offset=free;
        else if(style->justify==FMW_BETWEEN&&(grid_count?grid_count:nrow)>1)extra_gap+=free/((grid_count?grid_count:nrow)-1);
        i32 cx=x+offset,rowh=0;
        for(i32 k=0;k<nrow;k++){
            i32 id=ids[first+k];const fmw_node_t*n=&p->nodes[id];i32 cell=widths[k],cw=cell,dx=0;
            if(style->display==FMW_GRID){cw=width_of(n,cell);if(cw<cell&&(style->justify==FMW_CENTER||n->auto_center))dx=(cell-cw)/2;}
            else {cx+=n->margin_left+(n->margin_auto_left?auto_space:0);}
            rowh=max(rowh,node(p,b,id,cx+dx,cy+n->margin_top,cw,available_h,depth)+n->margin_top+n->margin_bottom);
            cx+=cell+extra_gap;if(style->display!=FMW_GRID)cx+=n->margin_right+(n->margin_auto_right?auto_space:0);
        }
        for(i32 k=0;k<nrow;k++){i32 id=ids[first+k];if(!b[id].valid)continue;const fmw_node_t*n=&p->nodes[id];i32 delta=max(0,rowh-b[id].h-n->margin_top-n->margin_bottom);
            if(style->items==FMW_CENTER)translate(p,b,id,0,delta/2);else if(style->items==FMW_END)translate(p,b,id,0,delta);}
        if(rowh)cy+=rowh+gap;
    }
    return cy>y?cy-y-gap:0;
}
i32 fmw_layout_viewport(const fmw_page_t*p,i32 width,i32 height,fmw_box_t*boxes){
    if(!p||!boxes||p->count>FMW_NODES||width<1||height<1)return 0;
    index_children(p);viewport_h=height;
    k_memset(boxes,0,sizeof(fmw_box_t)*FMW_NODES);
    if(p->root.hidden)return 0;
    intrinsic(p);
    i32 left=min(p->root.pad[3]+p->root.margin_left,(width-1)/2),right=min(p->root.pad[1]+p->root.margin_right,width-left-1);
    i32 top=p->root.pad[0]+p->root.margin_top;
    i32 doc=top+children(p,boxes,-1,&p->root,left,top,width-left-right,height,0)+p->root.pad[2]+p->root.margin_bottom;
    /* Parent-before-child second pass establishes the nearest positioned
     * containing block. Absolute/fixed nodes never enlarge normal flow. */
    for(u32 i=0;i<p->count;i++){
        const fmw_node_t*n=&p->nodes[i];if(n->hidden||!out_of_flow(n))continue;
        bool visible=true;u32 depth=0;for(i32 j=n->parent;j>=0;j=p->nodes[j].parent){if(p->nodes[j].hidden){visible=false;break;}depth++;}
        if(!visible||depth>FMW_DEPTH)continue;
        i32 x=0,y=0,w=width,h=height;
        if(n->pos!=FMW_FIXED)for(i32 j=n->parent;j>=0;j=p->nodes[j].parent){
            if(p->nodes[j].pos!=FMW_STATIC&&boxes[j].valid){x=boxes[j].x;y=boxes[j].y;w=boxes[j].w;h=boxes[j].h;break;}
        }
        bool left_set=n->offset_set&(1u<<FMW_LEFT),right_set=n->offset_set&(1u<<FMW_RIGHT);
        bool top_set=n->offset_set&(1u<<FMW_TOP),bottom_set=n->offset_set&(1u<<FMW_BOTTOM);
        i32 lo=off(n,FMW_LEFT,w),ro=off(n,FMW_RIGHT,w),to=off(n,FMW_TOP,h),bo=off(n,FMW_BOTTOM,h);
        i32 cw=n->width?width_of(n,w):left_set&&right_set?max(1,w-lo-ro):min(w,natural[i]);
        if(n->max_width)cw=min(cw,n->max_width);
        if(left_set)x+=lo;else if(right_set)x+=w-ro-cw;
        if(top_set)y+=to;
        i32 ch=node(p,boxes,(i32)i,x,y,cw,h,depth);
        if(!n->height&&top_set&&bottom_set&&h-to-bo>ch){boxes[i].h=h-to-bo;ch=boxes[i].h;}
        if(!top_set&&bottom_set&&boxes[i].valid)translate(p,boxes,(i32)i,0,h-bo-ch);
    }
    return max(1,doc);
}
i32 fmw_layout(const fmw_page_t*p,i32 width,fmw_box_t*boxes){return fmw_layout_viewport(p,width,768,boxes);}
/* Stable sibling stacking order (limited CSS stacking-context model). */
static i32 paint_ids[FMW_DEPTH+1u][FMW_NODES];
static void order_children(const fmw_page_t*p,i32 parent,u16*out,u32*used,u32 depth){
    if(depth>FMW_DEPTH)return;
    i32*ids=paint_ids[depth],count=0;
    for(i32 i=first_child[parent+1];i>=0;i=next_child[i]){
        i32 z=p->nodes[i].z_index,j=count++;
        while(j&&p->nodes[ids[j-1]].z_index>z){ids[j]=ids[j-1];j--;}
        ids[j]=(i32)i;
    }
    for(i32 j=0;j<count;j++){i32 id=ids[j];if(*used>=p->count)return;out[(*used)++]=(u16)id;order_children(p,id,out,used,depth+1);}
}
void fmw_paint_order(const fmw_page_t*p,u16*out){if(!p||!out||p->count>FMW_NODES)return;index_children(p);u32 used=0;order_children(p,-1,out,&used,0);while(used<p->count){out[used]=(u16)used;used++;}}
/* Rounded paint clipping, exact enough for bounded integer CSS corners. */
i32 fmw_corner_inset(i32 row,i32 height,i32 radius){
    if(radius<1||height<1||row<0||row>=height)return 0;
    i32 d=row<radius?radius-row-1:row>=height-radius?row-(height-radius):0;
    if(!d)return 0;
    i32 value=radius*radius-d*d,lo=0,hi=radius;
    while(lo<hi){i32 mid=(lo+hi+1)/2;if(mid*mid<=value)lo=mid;else hi=mid-1;}
    return radius-lo;
}
static i32 mix(i32 a,i32 b,u32 t){return a+(i32)(((i64)b-a)*t/1000);}
static u32 blend(u32 a,u32 b,u32 t){
    if(a==0xffffffffu||b==0xffffffffu)return t<500?a:b;
    return ((u32)mix((a>>16)&255,(b>>16)&255,t)<<16)|((u32)mix((a>>8)&255,(b>>8)&255,t)<<8)|(u32)mix(a&255,b&255,t);
}
static bool equal(const char*a,const char*b){while(*a&&*a==*b){a++;b++;}return *a==*b;}
fmw_visual_t fmw_visual(const fmw_page_t*p,u32 index,u32 elapsed){
    fmw_visual_t v={0,0xffffffffu,0,0,255};
    if(!p||index>=p->count)return v;
    const fmw_node_t*n=&p->nodes[index];v=(fmw_visual_t){n->color,n->bg,n->dx,n->dy,n->opacity};
    if(!n->duration||!n->animation[0])return v;
    for(u32 i=0;i<p->anim_count;i++){
        const fmw_animation_t*a=&p->anims[i];if(!equal(a->name,n->animation))continue;
        u32 t=n->repeat?(elapsed%n->duration)*1000u/n->duration:(elapsed<n->duration?elapsed:n->duration)*1000u/n->duration;
        if((a->from_mask|a->to_mask)&1)v.fg=blend(a->from_mask&1?a->from.color:n->color,a->to_mask&1?a->to.color:n->color,t);
        if((a->from_mask|a->to_mask)&2)v.bg=blend(a->from_mask&2?a->from.bg:n->bg,a->to_mask&2?a->to.bg:n->bg,t);
        if((a->from_mask|a->to_mask)&4)v.dx=mix(a->from_mask&4?a->from.dx:n->dx,a->to_mask&4?a->to.dx:n->dx,t);
        if((a->from_mask|a->to_mask)&8)v.dy=mix(a->from_mask&8?a->from.dy:n->dy,a->to_mask&8?a->to.dy:n->dy,t);
        if((a->from_mask|a->to_mask)&16)v.opacity=(u8)mix(a->from_mask&16?a->from.opacity:n->opacity,a->to_mask&16?a->to.opacity:n->opacity,t);
        break;
    }return v;
}

/* Preserve UTF-8 boundaries, explicit breaks and word-wrap in both layout
 * and paint. A long word splits only between complete code points. */
i32 fmw_text_line(const char*s,u32 at,i32 cols,char*out,u32 cap,u32*next){
    if(!s||!out||cap<2||!next||cols<1||!s[at])return 0;
    u32 start=at,last_space=0,n=0; i32 chars=0;
    while(s[at]&&s[at]!='\n'&&chars<cols){
        u32 bytes=1;u8 c=(u8)s[at];if(c>=0xc2&&c<=0xdf)bytes=2;else if(c>=0xe0&&c<=0xef)bytes=3;else if(c>=0xf0&&c<=0xf4)bytes=4;
        for(u32 k=1;k<bytes;k++)if(!s[at+k]||((u8)s[at+k]&0xc0)!=0x80){bytes=1;break;}
        if(n+bytes>=cap){if(!n){out[0]='?';out[1]=0;*next=at+bytes;return 1;}break;}if(s[at]==' ')last_space=at+1;
        at+=bytes;n+=bytes;chars++;
    }
    if(s[at]&&s[at]!='\n'&&s[at]!=' '&&last_space>start)at=last_space;
    if(at==start&&s[at]!='\n')at++;
    n=at-start;while(n&&s[start+n-1]==' ')n--;
    for(u32 j=0;j<n;j++)out[j]=s[start+j];out[n]=0;
    if(s[at]=='\n')at++;else while(s[at]==' ')at++;
    *next=at;return 1;
}
u32 fmw_bg_color(u32 top,u32 bottom,u32 row,u32 height){
    if(height<2)return top;if(row>=height)row=height-1;return blend(top,bottom,(u32)((u64)row*1000u/(height-1)));
}

i32 fmw_text_line_px(const char*s,u32 at,i32 width,i32 font,char*out,u32 cap,u32*next){
    if(!s||!out||cap<2||!next||width<1||!s[at])return 0;
    u32 start=at,last_space=0,used=0,count=0;u16 ends[224];
    while(s[at]&&s[at]!='\n'&&count<224u){
        u32 bytes=1;u8 c=(u8)s[at];if(c>=0xc2&&c<=0xdf)bytes=2;else if(c>=0xe0&&c<=0xef)bytes=3;else if(c>=0xf0&&c<=0xf4)bytes=4;
        for(u32 k=1;k<bytes;k++)if(!s[at+k]||((u8)s[at+k]&0xc0u)!=0x80u){bytes=1;break;}
        if(used+bytes>=cap){if(!used){out[0]='?';out[1]=0;*next=at+bytes;return 1;}break;}
        for(u32 k=0;k<bytes;k++)out[used+k]=s[at+k];
        at+=bytes;used+=bytes;ends[count++]=(u16)used;
    }
    out[used]=0;
    if(count>1&&fmw_measure_text(out,font)>width){
        u32 lo=1,hi=count;
        while(lo<hi){
            u32 mid=lo+(hi-lo+1)/2,cut=ends[mid-1];char saved=out[cut];
            out[cut]=0;bool fits=fmw_measure_text(out,font)<=width;out[cut]=saved;
            if(fits)lo=mid;else hi=mid-1;
        }
        used=ends[lo-1];at=start+used;
    }
    for(u32 j=start;j<at;j++)if(s[j]==' ')last_space=j+1;
    if(s[at]&&s[at]!='\n'&&s[at]!=' '&&last_space>start)at=last_space;
    if(at==start&&s[at]!='\n')at++;
    used=at-start;while(used&&s[start+used-1]==' ')used--;
    for(u32 j=0;j<used;j++)out[j]=s[start+j];out[used]=0;
    if(s[at]=='\n')at++;else while(s[at]==' ')at++;
    *next=at;return 1;
}

/* Even-odd fill for one bounded, closed, linear SVG subpath. */
bool fmw_svg_contains(const fmw_svg_path_t*p,i32 x,i32 y){
    if(!p||p->count<3||p->count>FMW_SVG_POINTS)return false;
    bool inside=false;
    for(u32 i=0,j=p->count-1;i<p->count;j=i++){
        i32 yi=p->y[i],yj=p->y[j],xi=p->x[i],xj=p->x[j];
        if((yi>y)==(yj>y))continue;
        i64 left=(i64)(x-xi)*(yj-yi),right=(i64)(xj-xi)*(y-yi);
        if((yj>yi&&left<right)||(yj<yi&&left>right))inside=!inside;
    }return inside;
}
