# app-id: counter-studio
# app-name: Counter Studio
# app-version: 1.1.0
# app-summary: Interactive SDK 1.1 demonstration
#ui:title=Counter Studio
#ui:text=Use arrows or Prev and Next to switch pages.
#ui:button=Increase|add count 1
#ui:button=Decrease|sub count 1
#ui:button=Show count|show @count
#ui:button=Reset|let count 0
#ui:button=Add ten|repeat 10 add count 1
#ui:button=Double|mul count 2
#ui:button=Half|div count 2
#ui:button=Threshold|when @count ge 10 show @count
#ui:button=All variables|vars
#ui:button=Battery|batteryinfo
#ui:button=Hardware|hwinfo
#ui:button=Help|sdkhelp
let count 0
echo Counter ready
show @count
