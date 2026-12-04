# app-id: sdk-math-studio
# app-name: Math Studio
# app-version: 1.2.0
# app-summary: Interactive integer SDK 1.2
#ui:title=Math Studio
#ui:text=Bounded arithmetic and persistent app-local variables.
#ui:button=Increase|inc count
#ui:button=Decrease|dec count
#ui:button=Show|show @count
#ui:button=Add 64|repeat 64 inc count
#ui:button=Limit 0-100|clamp count 0 100
#ui:button=Absolute|abs count
#ui:button=Negate|neg count
#ui:button=Swap|swap count other
#ui:button=List values|vars
#ui:button=Reset count|let count 0
#ui:button=Conditional|when @count gt 50 clamp count 0 50
#ui:button=Help|sdkhelp
let count 0
let other 100
echo Math Studio ready
show @count
