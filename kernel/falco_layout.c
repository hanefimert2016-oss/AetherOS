/* Integer box layout, bounded by DOM depth and 192 nodes. */
#include "falco_miniweb.h"
static i32 min(i32 a,i32 b){return a<b?a:b;}
static i32 max(i32 a,i32 b){return a>b?a:b;}
static i32 width_of(const fmw_node_t*n,i32 avail){
    i32 w=n->width?(n->width_pct?avail*n->width/100:n->width):avail;
    if(n->max_width)w=min(w,n->max_width);
    return max(1,min(avail,w));
}
static void translate(const fmw_page_t*p,fmw_box_t*b,i32 id,i32 dx,i32 dy){
    b[id].x+=dx;b[id].y+=dy;b[id].text_y+=dy;
    for(u32 i=(u32)id+1;i<p->count;i++)if(b[i].valid&&p->nodes[i].parent==id)translate(p,b,(i32)i,dx,dy);
}
/* One workspace for each recursion depth; layout is synchronous on the UI thread. Avoid exceeding the native 64KiB kernel stack. */
static i32 child_ids[17][FMW_NODES],child_widths[17][FMW_NODES];
static i32 children(const fmw_page_t*,fmw_box_t*,i32,const fmw_node_t*,i32,i32,i32,u32);
static i32 node(const fmw_page_t*p,fmw_box_t*b,i32 id,i32 x,i32 y,i32 w,u32 depth){
    const fmw_node_t*n=&p->nodes[id];if(n->hidden||depth>16)return 0;
    w=max(1,w);i32 pad=min(n->padding,max(0,(w-1)/2)),inside=max(1,w-2*pad);
    fmw_box_t*q=&b[id];q->x=x;q->y=y;q->w=w;q->valid=1;
    i32 size=max(4,n->font_px*55/100),step=max(8,n->font_px*(i32)n->line_height_pct/100);
    q->text_cols=max(1,min(160,inside/size));
    if(n->image_slot>=0&&n->image_width&&n->image_height){
        i32 iw=n->width?inside:min(inside,n->image_width);
        i32 ih=n->height?n->height:max(1,(i32)((u64)iw*n->image_height/n->image_width));
        q->h=ih+2*pad;q->text_y=y+pad;q->text_rows=0;return q->h;
    }
    u32 at=0;char line[224];q->text_rows=0;while(fmw_text_line(n->text,at,q->text_cols,line,sizeof line,&at))q->text_rows++;
    q->text_y=y+pad;
    i32 used=q->text_rows*step+(n->button?10:0);
    i32 ch=children(p,b,id,n,x+pad,y+pad+used+(used?n->gap:0),inside,depth+1);
    if(ch&&used)used+=n->gap;
    q->h=max(max((i32)n->height,(i32)n->min_height),2*pad+used+ch);
    if(!used&&!ch&&!n->height&&!n->min_height&&n->bg==0xffffffffu){q->valid=0;return 0;}
    return max(1,q->h);
}
static i32 children(const fmw_page_t*p,fmw_box_t*b,i32 parent,const fmw_node_t*style,i32 x,i32 y,i32 w,u32 depth){
    if(depth>16||w<1)return 0;
    i32*ids=child_ids[depth],count=0;
    for(u32 i=0;i<p->count;i++)if(p->nodes[i].parent==parent&&!p->nodes[i].hidden)ids[count++]=(i32)i;
    if(!count)return 0;
    i32 gap=min(style->gap,max(0,w/4)),cy=y;
    if(style->display==FMW_BLOCK||(style->display==FMW_FLEX&&style->column)){
        for(i32 j=0;j<count;j++){
            i32 id=ids[j];const fmw_node_t*n=&p->nodes[id];i32 margin=min(n->margin_x,(w-1)/2),cw=width_of(n,w-2*margin),dx=margin;
            if(style->items==FMW_CENTER||n->auto_center)dx=(w-cw)/2;else if(style->items==FMW_END)dx=w-cw-margin;
            i32 h=node(p,b,id,x+dx,cy+n->margin_top,cw,depth);
            if(h)cy+=h+gap+n->margin_top+n->margin_bottom;
        }return cy>y?cy-y-gap:0;
    }
    i32 j=0;
    while(j<count){
        i32 cols=style->display==FMW_GRID?max(1,min(style->grid_cols,w)):count-j;
        i32*widths=child_widths[depth],first=j,nrow=0,total=0,grow=0;
        if(style->display==FMW_GRID){
            cols=min(cols,max(1,(w+gap)/(gap+1)));
            i32 cell=max(1,(w-gap*(cols-1))/cols);
            while(nrow<cols&&j<count){widths[nrow++]=cell;j++;}total=nrow*cell+(nrow-1)*gap;
        }else{
            for(;j<count;j++){
                const fmw_node_t*n=&p->nodes[ids[j]];
                i32 cw=n->basis?min(w,n->basis):n->width?width_of(n,w):style->wrap?min(w,max(48,k_strlen(n->text)*8+2*n->padding)):max(1,(w-gap*(cols-1))/cols);
                if(nrow&&(total+gap+cw>w)&&style->wrap)break;
                if(nrow&&total+gap>=w)break;
                cw=min(cw,max(1,w-total-(nrow?gap:0)));
                widths[nrow++]=cw;total+=cw+(nrow>1?gap:0);grow+=n->grow;
            }
        }
        if(!nrow)break;
        i32 free=max(0,w-total),extra_gap=gap,offset=0;
        if(grow){i32 remain=free,g=grow;for(i32 k=0;k<nrow;k++){i32 ng=p->nodes[ids[first+k]].grow;if(ng&&g){i32 add=remain*ng/g;widths[k]+=add;remain-=add;g-=ng;}}free=remain;}
        if(style->justify==FMW_CENTER)offset=free/2;
        else if(style->justify==FMW_END)offset=free;
        else if(style->justify==FMW_BETWEEN&&nrow>1)extra_gap+=free/(nrow-1);
        i32 cx=x+offset,rowh=0;
        for(i32 k=0;k<nrow;k++){i32 id=ids[first+k];rowh=max(rowh,node(p,b,id,cx,cy,widths[k],depth));cx+=widths[k]+extra_gap;}
        for(i32 k=0;k<nrow;k++){i32 id=ids[first+k];if(!b[id].valid)continue;i32 delta=rowh-b[id].h;
            if(style->items==FMW_CENTER)translate(p,b,id,0,delta/2);else if(style->items==FMW_END)translate(p,b,id,0,delta);}
        if(rowh)cy+=rowh+gap;
    }
    return cy>y?cy-y-gap:0;
}
i32 fmw_layout(const fmw_page_t*p,i32 width,fmw_box_t*boxes){
    if(!p||!boxes||width<1)return 0;
    k_memset(boxes,0,sizeof(fmw_box_t)*FMW_NODES);
    if(p->root.hidden)return 0;
    i32 pad=min(p->root.padding,(width-1)/2);
    return 2*pad+children(p,boxes,-1,&p->root,pad,pad,width-2*pad,0);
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
        if(n+bytes>=cap)break;if(s[at]==' ')last_space=at+1;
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
