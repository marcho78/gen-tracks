import QtQuick

// A continuous family of spectral lines woven around a studio microphone.
// Draw once at the current display scale. No timers or idle animation.
Canvas {
    id:art
    renderStrategy:Canvas.Threaded
    property color tint:ui.accent
    property bool bright:ui.light
    property int hosts:1
    property bool centered:false
    onCenteredChanged:requestPaint()
    onTintChanged:requestPaint()
    onBrightChanged:requestPaint()
    onHostsChanged:requestPaint()
    onWidthChanged:requestPaint()
    onHeightChanged:requestPaint()
    onPaint:{
        if(width<=0||height<=0)return
        const c=getContext("2d")
        c.reset()
        const h=height,w=width
        const red="#fe9b85",violet="#bb97ff",sky="#72d9e6"
        const x=centered?w/2:w-h*.94,y=centered?h*.53:h*.48
        const wash=c.createRadialGradient(x,y,0,x,y,h*2.2)
        wash.addColorStop(0,ui.alpha(tint,bright?.42:.27))
        wash.addColorStop(.5,ui.alpha(violet,bright?.16:.155))
        wash.addColorStop(1,ui.alpha(tint,0))
        c.fillStyle=wash;c.fillRect(0,0,w,h)
        const amplitude=Math.min(1,w/(h*3))
        for(let j=0;j<48;j++){
            const t=j/48
            let color=t<.42?ui.mix(sky,tint,t/.42):t<.75?ui.mix(tint,violet,(t-.42)/.33):ui.mix(violet,red,(t-.75)/.25)
            const line=c.createLinearGradient(0,0,w,0)
            line.addColorStop(0,ui.alpha(color,0))
            line.addColorStop(.43,ui.alpha(color,.32))
            line.addColorStop(.73,ui.alpha(color,.92))
            line.addColorStop(1,ui.alpha(color,.24))
            c.beginPath()
            for(let n=0;n<=145;n++){
                const v=n/145
                const f=Math.sin(v*9.3+t*4.35+.1)
                const heightAt=h*(.53+amplitude*(f*(.22+.06*Math.cos(v*20-t*2))+.18*Math.sin(v*18.7+t*1.95)*Math.sin(Math.PI*v)+.14*(t-.5)))
                if(!n)c.moveTo(0,heightAt)
                else c.lineTo(w*v,heightAt)
            }
            c.lineWidth=.68
            c.strokeStyle=line
            c.stroke()
        }
        const size=centered?Math.min(h*.68,w*.56):h
        c.save();c.translate(x,y);c.scale(size/156,size/156)
        for(let i=0;i<3;i++){
            c.strokeStyle=ui.alpha(i===0?sky:i===1?violet:red,i<hosts?.68:.22)
            c.lineWidth=i<hosts?1.2:.8
            c.beginPath();c.arc(0,0,58+i*9,-1.38+i*1.65,.5+i*1.65);c.stroke()
            const a=.5+i*1.65
            c.fillStyle=i===0?sky:i===1?violet:red
            c.beginPath();c.arc(Math.cos(a)*(58+i*9),Math.sin(a)*(58+i*9),2.4,0,Math.PI*2);c.fill()
        }
        const halo=c.createRadialGradient(0,0,10,0,0,54)
        halo.addColorStop(0,"#343552");halo.addColorStop(1,"#191932")
        c.fillStyle=halo;c.beginPath();c.arc(0,0,53,0,Math.PI*2);c.fill()
        c.strokeStyle="#8e8cbb";c.lineWidth=1;c.stroke()
        c.rotate(.25);c.translate(0,-2)
        function pill(x,y,width,height,r){
            c.beginPath()
            c.moveTo(x+r,y);c.lineTo(x+width-r,y)
            c.quadraticCurveTo(x+width,y,x+width,y+r);c.lineTo(x+width,y+height-r)
            c.quadraticCurveTo(x+width,y+height,x+width-r,y+height);c.lineTo(x+r,y+height)
            c.quadraticCurveTo(x,y+height,x,y+height-r);c.lineTo(x,y+r)
            c.quadraticCurveTo(x,y,x+r,y)
            c.closePath();c.fill()
        }
        const body=c.createLinearGradient(-23,-10,23,10)
        body.addColorStop(0,"#a8a0ef");body.addColorStop(.23,"#efdcff");body.addColorStop(.52,"#bcb9fa")
        body.addColorStop(.85,"#7a85bf");body.addColorStop(1,"#514588")
        c.fillStyle=body;pill(-18,-36,36,54,18)
        for(let j=0;j<6;j++){
            const offset=j===0?9:12
            c.fillStyle="#39364f";pill(-offset,-29+5.6*j,offset*2,2.7,1.3)
            c.fillStyle="#15172c";pill(-offset,-29+5.6*j,offset*2,1.5,.7)
        }
        c.fillStyle="#36345a";pill(-8,5,16,6,3)
        c.fillStyle="#8af3d9";pill(-5,6,10,3,1.5)
        c.lineCap="round";c.strokeStyle=body;c.lineWidth=4.7
        c.beginPath();c.moveTo(-25,-8);c.lineTo(-25,0);c.arc(0,0,25,Math.PI,0,true);c.lineTo(25,-8);c.stroke()
        c.beginPath();c.moveTo(0,25);c.lineTo(0,36);c.moveTo(-12,36);c.lineTo(12,36);c.stroke()
        c.restore()
    }
}
