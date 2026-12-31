import QtQuick

Canvas {
    id: graphic
    // This background only changes with the theme. Draw the curves once
    // and let the scene graph resize them with the prompt field.
    width: 880
    height: 164
    renderStrategy: Canvas.Threaded
    transform: Scale {
        xScale: graphic.parent.width/graphic.width
        yScale: graphic.parent.height/graphic.height
    }
    property bool light: ui.light
    onLightChanged: requestPaint()
    onPaint: {
        const c=getContext("2d")
        const w=width, h=height
        if(w<=0 || h<=0) return
        c.clearRect(0,0,w,h)
        const glow=(x,y,r,color)=>{
            let g=c.createRadialGradient(w*x,h*y,0,w*x,h*y,r*h)
            g.addColorStop(0,color)
            g.addColorStop(1,"#00000000")
            c.fillStyle=g
            c.fillRect(0,0,w,h)
        }
        glow(.54,.62,1.1,light?"#298475ff":"#528475ff")
        glow(.86,.38,1.1,light?"#2cff7b92":"#4fff7090")
        const curve=(t,i,k)=>{
            let env=Math.pow(Math.sin(t*Math.PI),.60)
            let a=t*3.9*Math.PI -0.66+i*1.33+k*0.24
            let b=t*7.7*Math.PI+1.8+i*3.9
            return h*(.53 + env*(.23*Math.sin(a)+(.15*i+.04)*Math.cos(b)+.12*i-.015+Math.sin(t*17+i)*.040))
        }
        for(let l=0;l<3;l++){
            const grad=c.createLinearGradient(0,0,w,0)
            grad.addColorStop(0,"#00697dea")
            grad.addColorStop(.32,"#888c85ff")
            grad.addColorStop(.55,l===2?"#ffb5d2ff":"#ddcda4ff")
            grad.addColorStop(.72,l===0?"#f4ec8dfa":"#fffc8ad3")
            grad.addColorStop(.87,"#fffeac8f")
            grad.addColorStop(1,"#03ff9585")
            c.strokeStyle=grad
            const lines=l===0?55:26
            for(let i=0;i<lines;i++){
                let j=(i/(lines-1)-.5)*1.75
                c.globalAlpha=(light ? .48:.74)*(.18+Math.pow(Math.abs(j),2.5)*.96)
                c.lineWidth=l===0 ? .86:.57
                c.beginPath()
                for(let x=0;x<=w;x+=2) {
                    let y=curve(x/w,j,l)
                    if(x===0)c.moveTo(x,y);else c.lineTo(x,y)
                }
                c.stroke()
            }
        }
        c.globalAlpha=1
    }
}
