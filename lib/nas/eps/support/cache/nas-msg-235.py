ies = []
ies.append({ "iei" : "", "value" : "User data container", "type" : "User data container", "reference" : "9.9.4.24", "presence" : "M", "format" : "LV-E", "length" : "2-n"})
ies.append({ "iei" : "F-", "value" : "Release assistance indication", "type" : "EPS release assistance indication", "reference" : "9.9.4.25", "presence" : "O", "format" : "TV", "length" : "1"})
msg_list[key]["ies"] = ies
